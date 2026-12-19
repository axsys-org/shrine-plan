"""Native-persistence Foil build arena powered by foil-incremental.

One locked, atomically promoted arena per compiler/adapter/system identity.
The system itself (foil-incremental:prepare-fresh) validates Rex sources,
modules.tsv ownership, system/compiler keys, and iced dependency subject pins
directly inside the persisted arena. Python only keeps a fast content digest
for no-op cache hits and never computes dependency invalidation.
"""
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import tempfile
import time

import test_runner as runner

DIRTY_EVENT = re.compile(r'^\("TEST-DIRTY"\s+' + runner.ATOM + r'\)', re.M)


def inputs(source, template, wisp):
    source = Path(source)
    # Verify the frozen sources against the compiler actually in the snapshot.
    if (template / 'ready').read_text() != runner.compiler_key(wisp, source):
        raise RuntimeError('Frozen compiler inputs differ from staged compiler; rerun tests')
    modules = {}
    namespace = hashlib.sha256(b'foil-test-snapshot/v2-incremental\0')
    namespace.update((template / 'ready').read_bytes())
    namespace.update(Path(__file__).read_bytes())
    closure = runner.reaver_closure(['foil-test-cache', 'foil-test-runner', 'plangrm'], source)
    for path in sorted(source.rglob('*')):
        if not path.is_file():
            continue
        relative = path.relative_to(source)
        # Haskell evaluator and markdown docs never affect Wisp/Foil compilation;
        # src/plan/*.plan is already covered by template/ready.
        if relative.parts[0] in ('hs', 'plan') or path.suffix == '.md':
            continue
        if relative.parts[0] == 'reaver' and path.stem not in closure:
            continue
        content = hashlib.sha256(path.read_bytes()).hexdigest()
        if relative.parts[0] == 'foil' and path.suffix == '.foil':
            modules[relative.relative_to('foil').with_suffix('').as_posix()] = content
            if relative.parts[1] != 'sys':
                continue
        namespace.update(relative.as_posix().encode() + b'\0' + content.encode() + b'\0')
    return namespace.hexdigest(), modules


def _modules_digest(hashes):
    h = hashlib.sha256()
    for name, digest in sorted(hashes.items()):
        h.update(name.encode() + b'\0' + digest.encode() + b'\0')
    return h.hexdigest()


def _static_foil_graph(foil_root):
    import foil_layers
    graph = {}
    for p in sorted(foil_root.rglob('*.foil')):
        mod = p.relative_to(foil_root).with_suffix('').as_posix()
        graph[mod] = [d for d, _ in foil_layers.imports(p.read_text())
                      if (foil_root / (d + '.foil')).is_file()]
    return graph


def needs_parallel_build(wisp, template, source, targets, fresh=False, threshold=16):
    """Return True when >= threshold Foil targets are uncached or dirty.

    Fast host-only check against current.json (no Wisp process spawned).
    """
    if len(targets) < threshold:
        return False
    source = Path(source)
    key, hashes = inputs(source, template, wisp)
    namespace = runner.ROOT / '.check/test-artifacts' / key
    pointer = namespace / 'current.json'
    if fresh or not pointer.exists():
        return True
    try:
        previous = json.loads(pointer.read_text())
    except (OSError, ValueError):
        return True
    source_digest = _modules_digest(hashes)
    synced = set(previous.get('targets', []))
    if previous.get('source_digest') == source_digest and set(targets) <= synced:
        return False
    prev_hashes = previous.get('module_hashes')
    if not isinstance(prev_hashes, dict):
        # Legacy manifest without per-module hashes: estimate via missing targets.
        return len(set(targets) - synced) >= threshold or previous.get('source_digest') != source_digest
    changed = {m for m, h in hashes.items() if prev_hashes.get(m) != h}
    changed |= {m for m in prev_hashes if m not in hashes}
    if not changed:
        return len(set(targets) - synced) >= threshold
    graph = _static_foil_graph(source / 'foil')
    memo = {}

    def affected(mod):
        if mod in memo:
            return memo[mod]
        memo[mod] = False  # cycle guard
        dirty = mod in changed or any(affected(dep) for dep in graph.get(mod, ()))
        memo[mod] = dirty
        return dirty

    uncached_or_dirty = sum(1 for t in targets if t not in synced or affected(t))
    return uncached_or_dirty >= threshold


def prepare(wisp, template, source, targets, destination, timeout, phase_timings=False,
            fresh=False, cancel_event=None):
    """Sync the persisted incremental Foil arena and optionally clone to destination.

    When destination is None, keep the validated arena path in info['snapshot']
    and its lock in info['lock'] so callers can clone it into multiple workers under
    LOCK_SH without repeating preparation.
    A failed preparation raises without moving current.json. Callers may run
    the ordinary uncached adapter to preserve its per-module error reporting.
    """
    started = time.perf_counter()
    key, hashes = inputs(source, template, wisp)
    source_digest = _modules_digest(hashes)
    namespace = runner.ROOT / '.check/test-artifacts' / key
    namespace.mkdir(parents=True, exist_ok=True)
    lock_path = namespace / 'lock'
    with lock_path.open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        pointer = namespace / 'current.json'
        previous = json.loads(pointer.read_text()) if pointer.exists() and not fresh else None
        hit = bool(previous and previous.get('source_digest') == source_digest
                   and set(targets) <= set(previous['targets']))
        info = dict(key=key, hit=hit, dirty=[], compiled=0, runtime=[], process_seconds=0)
        if hit:
            generation = namespace / previous['generation']
            info['artifacts'] = previous['artifacts']
        else:
            generation = Path(tempfile.mkdtemp(prefix='generation-', dir=namespace))
            base = namespace / previous['generation'] / 'snap' if previous else template
            runner.copy_template(base, generation / 'snap')
            lines = []
            if phase_timings:
                import test_phase_profile as timing
                lines += ['(#bind test_measure (#module test-measure))',
                          timing.mark('begin', 'runtime.group', 'preparation')]
            if not previous:
                loads = ['(#bind fixture_tier (#module plangrm))',
                         '(#bind fixture_std (#module std))', '(#import fixture_std)',
                         '(#bind fixture_builder (#module foil-test-cache))',
                         '(#bind runner (#module foil-test-runner))',
                         '(define fixture_cache (Pin fixture_builder:empty-images))']
                if phase_timings:
                    lines.append(timing.mark('begin', 'module.load', 'fixture-adapter'))
                lines.extend(loads)
                if phase_timings:
                    lines.append(timing.mark('end', 'module.load', 'fixture-adapter'))
            # Wisp resets the active PLAN compiler to the boot tier on snapshot open;
            # reinstall the already-loaded P6 optimizer on every session (~1ms).
            lines.append('(Install fixture_tier:compileP6)')
            row = lambda names: '[' + ' '.join(runner.rvr_string(n) for n in names) + ']'
            lines.append('(define fixture_cache (Pin (fixture_builder:sync (Unpin fixture_cache) '
                         + row(targets) + ')))')
            if phase_timings:
                lines.append(timing.mark('end', 'runtime.group', 'preparation'))
            lines.append('(print "TEST-RUN-DONE")')
            prep_env = dict(os.environ, PL_CODE_WARMUP=os.environ.get('PL_CODE_WARMUP', '1000'))
            code, complete, seconds = runner.run_process(
                [wisp, '--file-root', str(source), 'snap', 'root', '_'], generation,
                '\n'.join(lines) + '\n', timeout, env=prep_env, cancel_event=cancel_event)
            if cancel_event is not None and cancel_event.is_set() and not complete:
                shutil.rmtree(generation, ignore_errors=True)
                return dict(key=key, hit=False, cancelled=True, dirty=[], compiled=0,
                            artifacts=previous['artifacts'] if previous else 0,
                            runtime=[], process_seconds=seconds,
                            prepare_seconds=time.perf_counter() - started)
            log = (generation / 'out.log').read_text(errors='replace')
            counts = re.findall(r'^\("TEST-CACHE"\s+' + runner.ATOM + r'\s+' + runner.ATOM + r'\)', log, re.M)
            if not runner.verdict(log, code, complete)[0] or len(counts) != 1:
                shutil.rmtree(generation / 'snap')
                raise RuntimeError(f'Test artifact preparation failed: {generation}/out.log')
            dirty = [runner.decode_atom(m.group(1)) for m in DIRTY_EVENT.finditer(log)]
            info.update(compiled=int(runner.decode_atom(counts[0][0])),
                        artifacts=int(runner.decode_atom(counts[0][1])),
                        dirty=dirty, process_seconds=seconds,
                        log=str(generation / 'out.log'))
            if phase_timings:
                info['runtime'] = timing.parse(runner.report_log(generation / 'out.log'))
            # Only the requested targets are guaranteed synced with current sources
            # if anything changed; when unchanged (0 dirty), prior targets stay valid.
            synced_targets = sorted(set(targets) | (set(previous['targets'])
                                                    if previous and previous.get('source_digest') == source_digest
                                                    else set()))
            manifest = dict(generation=generation.name, source_digest=source_digest,
                            module_hashes=hashes, artifacts=info['artifacts'],
                            targets=synced_targets, dirty=dirty)
            pending = generation / 'manifest.json'
            pending.write_text(json.dumps(manifest, indent=2) + '\n')
            pending.replace(pointer)
        info['prepare_seconds'] = time.perf_counter() - started
        info['snapshot'] = str(generation / 'snap')
        info['lock'] = str(lock_path)
        if destination is not None:
            copying = time.perf_counter()
            runner.copy_snapshot(generation / 'snap', destination)
            info['snapshot_copy_seconds'] = time.perf_counter() - copying
        else:
            info['snapshot_copy_seconds'] = 0.0
        # Keep only the active generation's arena; old logs stay for diagnostics.
        for old in namespace.glob('generation-*/snap'):
            if old.parent != generation:
                shutil.rmtree(old)
        return info


def clone_prepared(info, destination):
    """Clone a previously prepared snapshot into destination under a shared lock."""
    copying = time.perf_counter()
    with Path(info['lock']).open('r') as lock:
        fcntl.flock(lock, fcntl.LOCK_SH)
        runner.copy_snapshot(Path(info['snapshot']), destination)
    return time.perf_counter() - copying

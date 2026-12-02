"""Content-validated Foil compilation snapshots. Never persist test execution.

One locked, atomically published generation per compiler/adapter/system identity.
Ordinary Foil edits invalidate the changed modules and their recorded dependents
inside foil-test-cache. All other compilation inputs invalidate the namespace.
"""
import fcntl
import hashlib
import json
from pathlib import Path
import re
import shutil
import tempfile
import time

import test_runner as runner


def inputs(source, template, wisp):
    source = Path(source)
    # Verify the frozen sources against the compiler actually in the snapshot.
    if (template / 'ready').read_text() != runner.compiler_key(wisp, source):
        raise RuntimeError('Frozen compiler inputs differ from staged compiler; rerun tests')
    modules = {}
    namespace = hashlib.sha256(b'foil-test-snapshot/v1\0')
    namespace.update((template / 'ready').read_bytes())
    namespace.update(Path(__file__).read_bytes())
    namespace.update(Path(runner.__file__).read_bytes())
    closure = runner.reaver_closure(['foil-test-cache', 'foil-test-runner'], source)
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


def prepare(wisp, template, source, targets, destination, timeout, phase_timings=False, fresh=False):
    """Copy a validated prepared snapshot to destination; return build evidence.

    When destination is None, keep the validated generation path in info['snapshot']
    and its lock in info['lock'] so callers can clone it into multiple workers under
    LOCK_SH without repeating preparation.
    A failed preparation raises without moving current.json. Callers may run
    the ordinary uncached adapter to preserve its per-module error reporting.
    The lock also protects readers copying the selected immutable generation.
    """
    started = time.perf_counter()
    key, hashes = inputs(source, template, wisp)
    namespace = runner.ROOT / '.check/test-artifacts' / key
    namespace.mkdir(parents=True, exist_ok=True)
    lock_path = namespace / 'lock'
    with lock_path.open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        pointer = namespace / 'current.json'
        previous = json.loads(pointer.read_text()) if pointer.exists() and not fresh else None
        changed = sorted(name for name in hashes.keys() | (previous['hashes'].keys() if previous else set())
                         if not previous or hashes.get(name) != previous['hashes'].get(name))
        hit = bool(previous and not changed and set(targets) <= set(previous['targets']))
        info = dict(key=key, hit=hit, changed=changed, compiled=0, runtime=[], process_seconds=0)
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
                loads = ['(#bind fixture_std (#module std))', '(#import fixture_std)',
                         '(#bind fixture_builder (#module foil-test-cache))',
                         '(#bind runner (#module foil-test-runner))',
                         '(define fixture_cache (Pin 0))']
                if phase_timings:
                    lines.append(timing.mark('begin', 'module.load', 'fixture-adapter'))
                lines.extend(loads)
                if phase_timings:
                    lines.append(timing.mark('end', 'module.load', 'fixture-adapter'))
            row = lambda names: '[' + ' '.join(runner.rvr_string(n) for n in names) + ']'
            lines.append('(define fixture_cache (Pin (fixture_builder:build (Unpin fixture_cache) '
                         + row(changed if previous else []) + ' ' + row(targets) + ')))')
            if phase_timings:
                lines.append(timing.mark('end', 'runtime.group', 'preparation'))
            lines.append('(print "TEST-RUN-DONE")')
            code, complete, seconds = runner.run_process(
                [wisp, '--file-root', str(source), 'snap', 'root', '_'], generation,
                '\n'.join(lines) + '\n', timeout)
            log = (generation / 'out.log').read_text(errors='replace')
            counts = re.findall(r'^\("TEST-CACHE"\s+' + runner.ATOM + r'\s+' + runner.ATOM + r'\)', log, re.M)
            if not runner.verdict(log, code, complete)[0] or len(counts) != 1:
                shutil.rmtree(generation / 'snap')
                raise RuntimeError(f'Test artifact preparation failed: {generation}/out.log')
            info.update(compiled=int(runner.decode_atom(counts[0][0])),
                        artifacts=int(runner.decode_atom(counts[0][1])), process_seconds=seconds,
                        log=str(generation / 'out.log'))
            if phase_timings:
                info['runtime'] = timing.parse(runner.report_log(generation / 'out.log'))
            manifest = dict(generation=generation.name, hashes=hashes, artifacts=info['artifacts'],
                            targets=sorted(set(targets) | (set(previous['targets']) - set(changed)
                                                         if previous else set())))
            # Only roots requested in this preparation are guaranteed present
            # after reverse-dependency invalidation.
            if changed:
                manifest['targets'] = sorted(set(targets))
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
        # Successful old arenas are no longer needed. Keep their small logs
        # for result links, and remove snapshots only while holding the lock.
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

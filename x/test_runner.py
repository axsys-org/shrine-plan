"""Inventory-driven Reaver, Foil and doctest gate (stdlib Python only)."""
import argparse
import concurrent.futures
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parent.parent
# Print uses doubled quotes and doubled backslashes inside cords.
ATOM = r'("(?:[^"\\]|\\.|"")*"|[0-9]+)'
EVENT = re.compile(r'^\("TEST"\s+' + r'\s+'.join([ATOM] * 5) + r'\s*\)', re.M)
ERROR = re.compile(r'^\("ERROR"|Assertion .* failed|arena exhausted|deadlock', re.M)
NATIVE_WINDOW_COLLISION = re.compile(r'native address window 0x[0-9a-fA-F]+ is unavailable')
DONE = '"TEST-RUN-DONE"'


def decode_atom(token):
    if token.startswith('"'):
        return token[1:-1].replace('""', '"').replace('\\\\', '\\')
    # PLAN cords are packed little-endian naturals. The printer chooses
    # decimal for some text (notably text containing quotes or newlines).
    value = int(token)
    return value.to_bytes((value.bit_length() + 7) // 8, 'little').decode('utf-8', 'replace')


def events(log):
    rows = [tuple(decode_atom(x) for x in m.groups()) for m in EVENT.finditer(log)]
    return [r[:2] + tuple(x[2:] if x.startswith('~:') else x for x in r[2:]) for r in rows]


def verdict(log, returncode, completed=True):
    records = events(log)
    faults = [r for r in records if r[0] not in ('start', 'pass')]
    well_formed = len(records) == len(re.findall(r'^\("TEST"', log, re.M))
    finished = [r for r in records if r[0] != 'start']
    all_finished = all(any(end[1] == start[1] and
                           (end[2] == start[2] or end[2].startswith(start[2] + '/'))
                           for end in finished) for start in records if start[0] == 'start')
    done = re.search(r'^' + re.escape(DONE) + r'$', log, re.M)
    good = bool(all_finished and well_formed and completed and returncode == 0
                and done and not ERROR.search(log) and not faults)
    return good, records


def report_log(path):
    """Keep protocol records and failure context, skipping rendered state.

    The runtime indents continuation lines of top-level records. Preserve
    every TEST header, including malformed ones, so verdict stays closed
    on missing or invalid results. Full output remains in out.log.
    """
    output = []
    record = False
    context = 0
    with path.open(errors='replace') as source:
        for line in source:
            if line.startswith(('("TEST"', '("TEST-PHASE-')):
                record = True
            elif record and line and not line[0].isspace():
                record = False
            if ERROR.search(line):
                context = 1200
            if record or line.rstrip('\n') == DONE or line.startswith('"FETCH-ORDER-'):
                output.append(line)
            elif context:
                output.append(line[:context])
            context = max(0, context - len(line))
    return ''.join(output)


def reaver_closure(mods, source=None):
    source = source or ROOT / 'src'
    seen = set()
    pending = list(mods)
    while pending:
        mod = pending.pop()
        if mod in seen:
            continue
        seen.add(mod)
        path = source / 'reaver' / (mod + '.rvr')
        if path.exists():
            pending.extend(re.findall(r'\(#module ([\w-]+)\)', path.read_text()))
    return seen


def needs_corpus(mod):
    return 'foil-stage' in reaver_closure([mod])


def compiler_files(source=None):
    source = source or ROOT / 'src'
    # Test sources are loaded in disposable workers, never into this key.
    mods = reaver_closure(['foil-new-env', 'std', 'quip'], source)
    return [source / 'reaver' / (m + '.rvr') for m in mods
            if (source / 'reaver' / (m + '.rvr')).exists()]


def inventory():
    data = json.loads((ROOT / 'test-inventory.json').read_text())
    native_excluded = data.get('native_excluded', {})
    for mod in native_excluded:
        if not (ROOT / 'src/foil' / (mod + '.foil')).is_file():
            raise ValueError('missing native fixture: ' + mod)
    suites = []
    registered = set()
    for group in data['groups']:
        for mod in group['modules']:
            if mod in registered:
                raise ValueError('duplicate suite: ' + mod)
            registered.add(mod)
            suites.append(dict(name=mod, kind='reaver', target=mod,
                               entrypoint=data.get('entrypoints', {}).get(mod),
                               fixture=data.get('entrypoint_fixtures', {}).get(mod),
                               group=group['name'], fast=group['fast'],
                               timeout=group['timeout'], category=group['category'],
                               enabled=group.get('enabled', True),
                               reason=group.get('reason', 'Explicit selection only.')))
    for mod, reason in data['excluded'].items():
        if mod in registered:
            raise ValueError('registered and excluded: ' + mod)
        suites.append(dict(name=mod, kind='reaver', target=mod, group=mod,
                           fast=False, timeout=900, category='manual', enabled=False, reason=reason))
    known = registered | data['excluded'].keys()
    # Explicit suites may be executable demos without a test-style filename.
    # Still discover unregistered tests, and require every known file to exist.
    found = {p.stem for p in (ROOT / 'src/reaver').glob('*.rvr')
             if p.stem in known or p.stem.endswith('-tests') or p.stem.startswith('test-')}
    if found != known:
        raise ValueError(f'inventory drift: unclassified={sorted(found-known)}, missing={sorted(known-found)}')
    helpers = data.get('native_helpers', {})
    found_helpers = set()
    for path in sorted((ROOT / 'src/foil').rglob('*.foil')):
        mod = path.relative_to(ROOT / 'src/foil').with_suffix('').as_posix()
        if mod in helpers:
            found_helpers.add(mod)
        elif mod.startswith('tests/') or (mod.startswith('apps/') and path.stem == 'tests'):
            # Native fixtures now compile against the consolidated layer contexts.
            suites.append(dict(name='foil:' + mod, kind='native', target=mod,
                               group='native', fast=mod not in native_excluded, timeout=1800, category='foil',
                               enabled=mod not in native_excluded, reason=native_excluded.get(mod, '')))
        if re.search(r"^\s*'\s*\?=", path.read_text(), re.M):
            suites.append(dict(name='doc:' + mod, kind='docs', target=mod,
                               group='doctests', fast=True, timeout=900, category='docs', enabled=True))
    if found_helpers != helpers.keys():
        raise ValueError(f'missing native helpers: {sorted(helpers.keys() - found_helpers)}')
    for command in data['commands']:
        if not (ROOT / command['target']).is_file():
            raise ValueError('missing command target: ' + command['target'])
        suites.append(dict(command, kind='command', group=command['name'], enabled=True))
    return suites


def run_process(command, directory, source, timeout, env=None, cwd=None,
                max_attempts=5, clean_snap_on_retry=False, cancel_event=None):
    """Own the whole process group so timeouts also stop actor/child processes.

    Retries cleanly when Linux ASLR collides with Wisp's fixed native arena
    address window before the snapshot is opened.
    """
    directory.mkdir(parents=True, exist_ok=True)
    (directory / 'input').write_text(source)
    started = time.monotonic()
    for attempt in range(max_attempts):
        if cancel_event is not None and cancel_event.is_set():
            return -1, False, time.monotonic() - started
        with (directory / 'out.log').open('w') as out:
            with subprocess.Popen(command, cwd=cwd or directory, stdin=subprocess.PIPE,
                                  stdout=out, stderr=out, text=True, start_new_session=True,
                                  env=env) as proc:
                completed = True
                try:
                    if cancel_event is None:
                        proc.communicate(source, timeout=timeout)
                    else:
                        if proc.stdin is not None:
                            proc.stdin.write(source)
                            proc.stdin.close()
                        deadline = time.monotonic() + timeout
                        while True:
                            remaining = deadline - time.monotonic()
                            if cancel_event.is_set() or remaining <= 0:
                                completed = False
                                os.killpg(proc.pid, signal.SIGKILL)
                                proc.wait()
                                break
                            try:
                                proc.wait(timeout=min(0.1, remaining))
                                break
                            except subprocess.TimeoutExpired:
                                continue
                except (subprocess.TimeoutExpired, KeyboardInterrupt):
                    completed = False
                    os.killpg(proc.pid, signal.SIGKILL)
                    proc.communicate()
                code = proc.returncode
        if code == 0 or not completed or attempt + 1 == max_attempts:
            break
        log = (directory / 'out.log').read_text(errors='replace')
        if not NATIVE_WINDOW_COLLISION.search(log):
            break
        if clean_snap_on_retry:
            shutil.rmtree(directory / 'snap', ignore_errors=True)
    return code, completed, time.monotonic() - started


def digest(paths):
    h = hashlib.sha256()
    for p in sorted(paths):
        h.update(str(p.relative_to(ROOT) if p.is_relative_to(ROOT) else p).encode())
        h.update(p.read_bytes())
    return h.hexdigest()[:16]


_CLONEFILE = None
if sys.platform == 'darwin':
    try:
        import ctypes
        _libc = ctypes.CDLL(None)
        _clone = _libc.clonefile
        _clone.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32]
        _clone.restype = ctypes.c_int
        _CLONEFILE = _clone
    except (OSError, AttributeError):
        _CLONEFILE = None


def copy_tree(source, dest):
    if _CLONEFILE is not None and _CLONEFILE(os.fsencode(source), os.fsencode(dest), 0) == 0:
        return
    shutil.copytree(source, dest)


def copy_snapshot(source, dest):
    # PR #53 stores the committed snapshot in one native arena. Lock files
    # belong to the runtime opening the copy; cache metadata stays at source.
    # Sources in /nix/store are 0444; ensure the copied arena is writable.
    dest.mkdir(parents=True)
    src = source / 'arena.dat'
    dst = dest / 'arena.dat'
    if _CLONEFILE is not None and _CLONEFILE(os.fsencode(src), os.fsencode(dst), 0) == 0:
        os.chmod(dst, 0o644)
        return
    shutil.copyfile(src, dst)
    os.chmod(dst, 0o644)


EDEN_STAGE_MODULES = ['std', 'plangrm', 'eden', 'foil-bootstrap']
LIBRARY_SYSTEM_ROOTS = ['sys/slots', 'sys/types', 'sys/shrine']
LIBRARY_KERNEL = ['stdlib/runtime']
NIX_ARENA_ENV = {
    'boot-arena': 'SHRINE_BOOT_ARENA',
    'compiler-arena': 'SHRINE_COMPILER_ARENA',
    'eden-modules-arena': 'SHRINE_EDEN_MODULES_ARENA',
    'core-library-arena': 'SHRINE_CORE_LIBRARY_ARENA',
}


def foil_closure(roots, foil_root=None, extra_modules=None):
    """Transitive Foil module closure as sorted (module_name, Path) pairs."""
    import foil_layers
    foil_root = Path(foil_root) if foil_root is not None else ROOT / 'src/foil'
    extra = {name: Path(path) for name, path in (extra_modules or {}).items()}
    seen = {}
    pending = list(LIBRARY_SYSTEM_ROOTS) + list(roots)
    while pending:
        mod = pending.pop()
        if mod in seen:
            continue
        path = extra.get(mod)
        if path is None:
            candidate = foil_root / (mod + '.foil')
            if candidate.is_file():
                path = candidate
        if path is None or not path.is_file():
            continue
        seen[mod] = path
        for dep, _ in foil_layers.imports(path.read_text()):
            if dep not in seen:
                pending.append(dep)
    return sorted(seen.items())


def _validate_nix_arena(out, wisp, expected_warmup=None):
    out = Path(out)
    if not (out / 'arena.dat').is_file() or not (out / 'wisp-path').is_file():
        return None
    try:
        built_wisp = Path((out / 'wisp-path').read_text().strip()).resolve()
        actual_wisp = Path(wisp).resolve()
    except OSError:
        return None
    if built_wisp != actual_wisp:
        return None
    if expected_warmup is not None:
        if not (out / 'warmup').is_file():
            return None
        if (out / 'warmup').read_text().strip() != str(expected_warmup):
            return None
    return out


def nix_arena(attr, wisp, timeout, expected_warmup=None):
    """Resolve a pre-built Nix arena derivation if enabled and matching wisp."""
    if os.environ.get('SHRINE_NIX_CACHE', '1') == '0':
        return None
    env_var = NIX_ARENA_ENV.get(attr)
    if env_var and os.environ.get(env_var):
        return _validate_nix_arena(os.environ[env_var], wisp, expected_warmup)
    if not (ROOT / 'flake.nix').is_file() or not (ROOT / 'flake.lock').is_file():
        return None
    if not Path(wisp).is_file():
        return None
    nix = shutil.which('nix')
    if not nix:
        return None
    roots_dir = ROOT / '.check/nix-roots'
    roots_dir.mkdir(parents=True, exist_ok=True)
    gc_link = roots_dir / attr
    cmd = [
        nix, '--extra-experimental-features', 'nix-command flakes',
        'build', '--no-update-lock-file', '--print-out-paths',
        '--out-link', str(gc_link),
        f'path:{ROOT}#{attr}',
    ]
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
    except (OSError, subprocess.TimeoutExpired) as error:
        print(f'Nix arena {attr} unavailable ({error}); falling back to local staging',
              file=sys.stderr, flush=True)
        return None
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout).strip().splitlines()[-3:]
        print(f'Nix arena {attr} build failed; falling back to local staging: '
              + ' | '.join(detail), file=sys.stderr, flush=True)
        return None
    lines = [line.strip() for line in proc.stdout.splitlines() if line.strip()]
    if not lines:
        return None
    return _validate_nix_arena(lines[-1], wisp, expected_warmup)


def _adopt_nix_arena(nix_out, template, metadata, cache):
    directory = Path(tempfile.mkdtemp(prefix='adopt-', dir=cache))
    try:
        prepared = directory / 'snap'
        copy_snapshot(nix_out, prepared)
        for name, content in metadata.items():
            (prepared / name).write_text(content)
        if template.exists():
            shutil.rmtree(template)
        prepared.rename(template)
    finally:
        shutil.rmtree(directory, ignore_errors=True)
    return template


def compiler_key(wisp, source=None):
    if source is not None:
        # Normalize frozen paths to the checkout names used by stage().
        files = [(ROOT / 'src' / p.relative_to(source), p)
                 for p in [*compiler_files(source), *(source / 'plan').glob('*.plan')]]
        files += [(Path(wisp), Path(wisp)), (ROOT / 'x/stage-lib', ROOT / 'x/stage-lib')]
        h = hashlib.sha256()
        for name, path in sorted(files):
            h.update(str(name.relative_to(ROOT) if name.is_relative_to(ROOT) else name).encode())
            h.update(path.read_bytes())
        return 'compiler-sovereign-v3-' + h.hexdigest()[:16]
    inputs = [*compiler_files(), *(ROOT / 'src/plan').glob('*.plan'),
              Path(wisp), ROOT / 'x/stage-lib']
    return 'compiler-sovereign-v3-' + digest(inputs)


def modules_key(base_key, modules, extra=''):
    files = [ROOT / 'src/reaver' / (m + '.rvr') for m in reaver_closure(modules)
             if (ROOT / 'src/reaver' / (m + '.rvr')).exists()]
    return hashlib.sha256((base_key + '\n' + ' '.join(modules) + '\n'
                           + digest(files) + '\n' + extra).encode()).hexdigest()[:16]


def library_key(base_key, mounts, warmup='1000'):
    modules = [(module, Path(path)) for _, bag in mounts for module, path in sorted(bag.items())]
    extra = {module: path for module, path in modules}
    closure = foil_closure(LIBRARY_KERNEL + [module for module, _ in modules],
                           ROOT / 'src/foil', extra)
    effective_warmup = os.environ.get('PL_CODE_WARMUP', warmup)
    described = hashlib.sha256(b'library-v2\0')
    described.update((base_key + '\n' + str(effective_warmup) + '\n').encode())
    manifest = ROOT / 'src/foil/modules.tsv'
    described.update(b'modules.tsv\0' + manifest.read_bytes() + b'\0')
    for module, path in closure:
        described.update(module.encode() + b'\0' + path.read_bytes() + b'\0')
    return described.hexdigest()[:16]


def mount_layer_key(base_key, number, mounts, warmup='1000'):
    modules = [(module, Path(path)) for _, bag in mounts for module, path in sorted(bag.items())]
    extra = {module: path for module, path in modules}
    core_mods = {m for m, _ in foil_closure(LIBRARY_KERNEL, ROOT / 'src/foil')}
    closure = [(m, p) for m, p in foil_closure([m for m, _ in modules], ROOT / 'src/foil', extra)
               if m not in core_mods]
    effective_warmup = os.environ.get('PL_CODE_WARMUP', warmup)
    described = hashlib.sha256(b'mount-layer-v1\0')
    described.update((base_key + '\n' + str(number) + '\n' + str(effective_warmup) + '\n').encode())
    manifest = ROOT / 'src/foil/modules.tsv'
    described.update(b'modules.tsv\0' + manifest.read_bytes() + b'\0')
    for module in sorted(extra):
        described.update(b'root\0' + module.encode() + b'\0')
    for module, path in closure:
        described.update(module.encode() + b'\0' + path.read_bytes() + b'\0')
    return described.hexdigest()[:16]


def system_key(base_key, number, warmup='1000'):
    closure = foil_closure(LIBRARY_KERNEL, ROOT / 'src/foil')
    effective_warmup = os.environ.get('PL_CODE_WARMUP', warmup)
    described = hashlib.sha256(b'system-v2\0')
    described.update((base_key + '\n' + str(number) + '\n' + str(effective_warmup) + '\n').encode())
    manifest = ROOT / 'src/foil/modules.tsv'
    described.update(b'modules.tsv\0' + manifest.read_bytes() + b'\0')
    for module, path in closure:
        described.update(module.encode() + b'\0' + path.read_bytes() + b'\0')
    return described.hexdigest()[:16]


def stage(wisp, fresh, timeout):
    cache = ROOT / '.check'
    cache.mkdir(exist_ok=True)
    # A runtime change invalidates boot just like PLAN changes do.
    planhash = digest([* (ROOT / 'src/plan').glob('*.plan'), Path(wisp), ROOT / 'x/stage-lib'])
    key = compiler_key(wisp)
    template = cache / ('template-' + key)
    with (cache / 'stage.lock').open('w') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (template / 'ready').exists() and (template / 'arena.dat').is_file() and not fresh:
            return template
        if not fresh:
            nix_out = nix_arena('compiler-arena', wisp, timeout)
            if nix_out is not None and key == compiler_key(wisp):
                print(f'Using Nix compiler-arena: {nix_out}', flush=True)
                return _adopt_nix_arena(nix_out, template,
                                        dict(planhash=planhash, ready=key), cache)
        directory = Path(tempfile.mkdtemp(prefix='stage-', dir=cache))
        print(f'Staging {key}: {directory}', flush=True)
        boot_files = [ROOT / 'src/reaver' / (m + '.rvr')
                      for m in reaver_closure(['std', 'quip', 'rex'])
                      if (ROOT / 'src/reaver' / (m + '.rvr')).exists()]
        boot = cache / ('boot-' + planhash + '-' + digest(boot_files))
        if (boot / 'arena.dat').is_file() and not fresh:
            copy_snapshot(boot, directory / 'snap')
        else:
            env = dict(os.environ, WISP=wisp, TEST_ROOT=str(ROOT))
            code, complete, _ = run_process(
                ['sh', '-ec', '. "$TEST_ROOT/x/stage-lib"; stage_repl "$WISP" "$TEST_ROOT"'],
                directory, '', timeout, env, clean_snap_on_retry=True)
            log = (directory / 'out.log').read_text(errors='replace')
            if code or not complete or ERROR.search(log):
                raise RuntimeError(f'boot failed (exit={code}, completed={complete}): {directory}/out.log')
            (directory / 'out.log').rename(directory / 'boot.log')
            if boot.exists():
                shutil.rmtree(boot)
            copy_snapshot(directory / 'snap', boot)
        module = 'foil-new-env'
        source = f'(#bind stage (#module {module}))\n(print "TEST-RUN-DONE")\n'
        code, complete, _ = run_process([wisp, '--file-root', str(ROOT / 'src'), 'snap', 'root', '_'],
                                        directory, source, timeout)
        log = (directory / 'out.log').read_text(errors='replace')
        if not verdict(log, code, complete)[0]:
            raise RuntimeError(f'staging failed: {directory}/out.log')
        if key != compiler_key(wisp):
            raise RuntimeError('Compiler inputs changed during staging; rerun tests')
        # Never expose a half-built template to a reader.
        prepared = directory / 'snap'
        (prepared / 'planhash').write_text(planhash)
        (prepared / 'ready').write_text(key)
        if template.exists():
            shutil.rmtree(template)
        prepared.rename(template)
    return template


def stage_modules(wisp, base, modules, timeout, extra=''):
    """A template that already holds these Reaver modules, built once on another template.

    A session that binds a module the template does not hold compiles it then and there. A world's first
    start binds the whole of its bootstrap, so it compiled the same modules again in every world; here they
    are compiled once for a checkout and a runtime, and a world starts from the result. `extra` is source
    the template's session runs after the binds (a name a later session expects to find defined)."""
    cache = ROOT / '.check'
    cache.mkdir(exist_ok=True)
    base_key = (base / 'ready').read_text() if base is not None else compiler_key(wisp)
    key = modules_key(base_key, modules, extra)
    template = cache / ('template-modules-' + key)
    with (cache / 'stage.lock').open('w') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (template / 'ready').exists() and (template / 'arena.dat').is_file():
            return template
        if (list(modules) == EDEN_STAGE_MODULES and extra == ''
                and base_key == compiler_key(wisp)):
            nix_out = nix_arena('eden-modules-arena', wisp, timeout)
            if nix_out is not None and key == modules_key(compiler_key(wisp), modules, extra):
                print(f'Using Nix eden-modules-arena: {nix_out}', flush=True)
                return _adopt_nix_arena(nix_out, template, dict(ready=key), cache)
    if base is None:
        base = stage(wisp, False, timeout)
    with (cache / 'stage.lock').open('w') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (template / 'ready').exists() and (template / 'arena.dat').is_file():
            return template
        directory = Path(tempfile.mkdtemp(prefix='stage-', dir=cache))
        print(f'Staging modules {key}: {directory}', flush=True)
        copy_snapshot(base, directory / 'snap')
        source = ''.join(f'(#bind staged_{i} (#module {module}))\n' for i, module in enumerate(modules))
        code, complete, _ = run_process([wisp, '--file-root', str(ROOT / 'src'), 'snap', 'root', '_'],
                                        directory, source + extra + '(print "TEST-RUN-DONE")\n', timeout)
        log = (directory / 'out.log').read_text(errors='replace')
        if not verdict(log, code, complete)[0]:
            raise RuntimeError(f'staging modules failed: {directory}/out.log')
        prepared = directory / 'snap'
        (prepared / 'ready').write_text(key)
        if template.exists():
            shutil.rmtree(template)
        prepared.rename(template)
        shutil.rmtree(directory, ignore_errors=True)   # the log is kept only when staging failed
    return template


def stage_library(wisp, base, mounts, timeout, warmup='1000'):
    """A world template that also holds the library: the kernel and these mounts' modules, compiled once.

    Every world used to compile the kernel library and each of its mounts' modules under its own node's
    name, so nothing one world compiled was the same value in another. Whatever among them does not depend
    on the name of the world that runs it is compiled and published here once, under the system's
    authority (foil-bootstrap.rvr: build-library), from the sources of this checkout, and kept in a
    template beside the compiler's. A world started from it takes the library as its trusted publication
    and compiles only what does depend on its name and what it reads differently. `mounts` are (name,
    {module: path}) pairs. Keyed by the transitive Foil closure of the kernel and mounts' modules and the
    template it is built on; built on the compiler under the tier worlds run."""
    cache = ROOT / '.check'
    cache.mkdir(exist_ok=True)
    modules = [(module, Path(path)) for _, bag in mounts for module, path in sorted(bag.items())]
    eden_base_key = modules_key(compiler_key(wisp), EDEN_STAGE_MODULES)
    base_key = (base / 'ready').read_text() if base is not None else eden_base_key
    effective_warmup = os.environ.get('PL_CODE_WARMUP', warmup)
    key = library_key(base_key, mounts, warmup)
    template = cache / ('template-library-' + key)
    with (cache / 'stage.lock').open('w') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (template / 'ready').exists() and (template / 'arena.dat').is_file():
            return template
        if not modules and base_key == eden_base_key:
            nix_out = nix_arena('core-library-arena', wisp, timeout,
                                expected_warmup=effective_warmup)
            if nix_out is not None and key == library_key(eden_base_key, mounts, warmup):
                print(f'Using Nix core-library-arena: {nix_out}', flush=True)
                return _adopt_nix_arena(nix_out, template, dict(ready=key), cache)
    if base is None:
        base = stage_modules(wisp, None, EDEN_STAGE_MODULES, timeout)
    with (cache / 'stage.lock').open('w') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (template / 'ready').exists() and (template / 'arena.dat').is_file():
            return template
        directory = Path(tempfile.mkdtemp(prefix='stage-', dir=cache))
        print(f'Staging library {key}: {directory}', flush=True)
        # The session reads every module by its name beneath foil/, the mounts' beside the kernel's.
        shutil.copytree(ROOT / 'src', directory / 'src')
        for module, path in modules:
            target = directory / 'src/foil' / (module + '.foil')
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, target)
        copy_snapshot(base, directory / 'snap')
        names = ' '.join(rvr_string(name) for name in LIBRARY_KERNEL + [module for module, _ in modules])
        source = ('(#bind library_tier (#module plangrm))\n(Install library_tier:compileP6)\n'
                  '(#bind library_eden (#module eden))\n(#bind library_bootstrap (#module foil-bootstrap))\n'
                  f'(define staged_library (library_bootstrap:build-library (Pin library_eden:start) [{names}]))\n'
                  '(print ["LIBRARY-STAGED" (library_bootstrap:library-names staged_library)])\n'
                  '(print "TEST-RUN-DONE")\n')
        code, complete, seconds = run_process(
            [wisp, '--file-root', str(directory / 'src'), 'snap', 'root', '_'], directory, source, timeout,
            dict(os.environ, PL_CODE_WARMUP=effective_warmup))
        log = (directory / 'out.log').read_text(errors='replace')
        if not verdict(log, code, complete)[0] or not re.search(r'^\((?:0\s+)?"LIBRARY-STAGED"', log, re.M):
            raise RuntimeError(f'staging the library failed: {directory}/out.log')
        print(f'Library staged in {seconds:.0f} s', flush=True)
        prepared = directory / 'snap'
        (prepared / 'ready').write_text(key)
        if template.exists():
            shutil.rmtree(template)
        prepared.rename(template)
        shutil.rmtree(directory, ignore_errors=True)
    return template


def stage_mount_layer(wisp, base, number, mounts, timeout, warmup='1000'):
    """Incrementally layer mount Foil modules on top of the core library arena.

    Keeps the core /sys library (stdlib/runtime) immutable and Nix-cacheable while
    compiling only mount modules (and any non-core dependencies) under /<number>/lib.
    When a prior mount layer exists for the same (core_library, node), seeds from it
    so foil-incremental recompiles only the edited or newly added mount modules.
    """
    modules = [(module, Path(path)) for _, bag in mounts for module, path in sorted(bag.items())]
    if base is None:
        base = stage_library(wisp, None, [], timeout, warmup)
    if not modules:
        return base
    cache = ROOT / '.check'
    cache.mkdir(exist_ok=True)
    base_key = (base / 'ready').read_text()
    effective_warmup = os.environ.get('PL_CODE_WARMUP', warmup)
    key = mount_layer_key(base_key, number, mounts, warmup)
    template = cache / ('template-mounts-' + key)
    seed_pointer = cache / f'mounts-latest-{base_key}-{number}.txt'
    with (cache / 'stage.lock').open('w') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (template / 'ready').exists() and (template / 'arena.dat').is_file():
            return template
        seed_snap = base
        prior_expr = '[]'
        if seed_pointer.is_file():
            prior_name = seed_pointer.read_text().strip()
            prior_tpl = cache / prior_name
            if ((prior_tpl / 'ready').exists()
                    and (prior_tpl / 'arena.dat').is_file()
                    and (prior_tpl / 'has-staged-mounts').is_file()):
                seed_snap = prior_tpl
                prior_expr = 'staged_mounts'
        directory = Path(tempfile.mkdtemp(prefix='stage-mounts-', dir=cache))
        print(f'Staging mount layer {key}: {directory}', flush=True)
        shutil.copytree(ROOT / 'src', directory / 'src')
        for module, path in modules:
            target = directory / 'src/foil' / (module + '.foil')
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, target)
        copy_snapshot(seed_snap, directory / 'snap')
        names = ' '.join(rvr_string(module) for module, _ in modules)
        source = (
            '(#bind mount_tier (#module plangrm))\n(Install mount_tier:compileP6)\n'
            '(#bind mount_bootstrap (#module foil-bootstrap))\n'
            '(#bind mount_source (#module foil-source))\n'
            '(#bind mount_quip (#module quip))\n'
            '(#bind mount_std (#module std))\n(#import mount_std)\n'
            f'(define (_mount_resolve name) (Weld [["x" {number}] ["ts" "lib"]] (mount_source:module-segments name)))\n'
            f'(define staged_mounts (mount_bootstrap:build-mount-layer (mount_quip:IOTA-X {number}) staged_library _mount_resolve {prior_expr} [{names}]))\n'
            '(print "TEST-RUN-DONE")\n'
        )
        code, complete, seconds = run_process(
            [wisp, '--file-root', str(directory / 'src'), 'snap', 'root', '_'], directory, source, timeout,
            dict(os.environ, PL_CODE_WARMUP=effective_warmup))
        log = (directory / 'out.log').read_text(errors='replace')
        match = re.search(r'^\((?:0\s+)?"MOUNT-LAYER-STAGED"\s+([0-9]+)\s+([0-9]+)\)', log, re.M)
        if not verdict(log, code, complete)[0] or not match:
            raise RuntimeError(f'staging mount layer failed: {directory}/out.log')
        print(f'Mount layer staged in {seconds:.1f}s '
              f'({match.group(1)} compiled, {match.group(2)} staged)', flush=True)
        prepared = directory / 'snap'
        (prepared / 'ready').write_text(key)
        (prepared / 'has-staged-mounts').write_text('1\n')
        if template.exists():
            shutil.rmtree(template)
        prepared.rename(template)
        tmp_ptr = seed_pointer.with_suffix('.tmp')
        tmp_ptr.write_text(template.name + '\n')
        tmp_ptr.replace(seed_pointer)
        shutil.rmtree(directory, ignore_errors=True)
    return template


def stage_system(wisp, base, number, timeout, warmup='1000'):
    """A cached world template holding build-system for local/reloadable runtime worlds.

    Used when --wire-port or EDEN_LIBRARY=world keeps stdlib/runtime under /<self>/lib
    so live core reload preserves nominal type identity without recompiling build-system
    from scratch on every launch.
    """
    cache = ROOT / '.check'
    cache.mkdir(exist_ok=True)
    eden_base_key = modules_key(compiler_key(wisp), EDEN_STAGE_MODULES)
    base_key = (base / 'ready').read_text() if base is not None else eden_base_key
    effective_warmup = os.environ.get('PL_CODE_WARMUP', warmup)
    key = system_key(base_key, number, warmup)
    template = cache / ('template-system-' + key)
    with (cache / 'stage.lock').open('w') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (template / 'ready').exists() and (template / 'arena.dat').is_file():
            return template
    if base is None:
        base = stage_modules(wisp, None, EDEN_STAGE_MODULES, timeout)
    with (cache / 'stage.lock').open('w') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (template / 'ready').exists() and (template / 'arena.dat').is_file():
            return template
        directory = Path(tempfile.mkdtemp(prefix='stage-sys-', dir=cache))
        print(f'Staging system {key}: {directory}', flush=True)
        shutil.copytree(ROOT / 'src', directory / 'src')
        copy_snapshot(base, directory / 'snap')
        source = ('(#bind sys_tier (#module plangrm))\n(Install sys_tier:compileP6)\n'
                  '(#bind sys_eden (#module eden))\n(#bind sys_bootstrap (#module foil-bootstrap))\n'
                  '(#bind sys_source (#module foil-source))\n(#bind sys_quip (#module quip))\n'
                  '(#bind sys_std (#module std))\n(#import sys_std)\n'
                  f'(define (_sys_resolve name) (Weld [["x" {number}] ["ts" "lib"]] (sys_source:module-segments name)))\n'
                  f'(define _sys_slot [(sys_quip:IOTA-X {number}) (sys_quip:IOTA-TS "compiler") (sys_quip:IOTA-TS "artifact")])\n'
                  '(define staged_system (sys_bootstrap:build-system (Pin sys_eden:start) _sys_resolve _sys_slot))\n'
                  '(print ["SYSTEM-STAGED" (Sz (sys_bootstrap:system-images staged_system))])\n'
                  '(print "TEST-RUN-DONE")\n')
        code, complete, seconds = run_process(
            [wisp, '--file-root', str(directory / 'src'), 'snap', 'root', '_'], directory, source, timeout,
            dict(os.environ, PL_CODE_WARMUP=effective_warmup))
        log = (directory / 'out.log').read_text(errors='replace')
        if not verdict(log, code, complete)[0] or not re.search(r'^\((?:0\s+)?"SYSTEM-STAGED"', log, re.M):
            raise RuntimeError(f'staging the system failed: {directory}/out.log')
        print(f'System staged in {seconds:.0f} s', flush=True)
        prepared = directory / 'snap'
        (prepared / 'ready').write_text(key)
        if template.exists():
            shutil.rmtree(template)
        prepared.rename(template)
        shutil.rmtree(directory, ignore_errors=True)
    return template


def rvr_string(value):
    # CLI selections are resolved through the inventory, never raw code.
    return '"' + value.replace('\\', '\\\\').replace('"', '""') + '"'


def copy_template(source, dest):
    # Workers copy the immutable compiler template under its publication lock.
    lock_path = source.resolve().parent / 'stage.lock'
    if source.name.startswith('template-') and lock_path.exists():
        with lock_path.open('r') as lock:
            fcntl.flock(lock, fcntl.LOCK_SH)
            copy_snapshot(source, dest)
    else:
        copy_snapshot(source, dest)


def stage_fixture(wisp, base, source, fixture, timeout, fresh=False):
    """Build a shared Reaver test fixture once into a reusable snapshot template."""
    module, entry = fixture
    source = Path(source)
    cache = ROOT / '.check'
    closure = reaver_closure([module], source)
    h = hashlib.sha256(b'fixture-template/v1\0')
    h.update(((base / 'ready').read_text() + '\n' + module + ':' + entry + '\n').encode())
    for path in sorted(source.rglob('*')):
        if not path.is_file():
            continue
        relative = path.relative_to(source)
        if relative.parts[0] in ('hs', 'plan') or path.suffix == '.md':
            continue
        if relative.parts[0] == 'reaver' and path.stem not in closure:
            continue
        h.update(relative.as_posix().encode() + b'\0' + path.read_bytes() + b'\0')
    key = h.hexdigest()[:16]
    tag = f'{module}:{entry}'
    template = cache / ('template-fixture-' + key)
    with (cache / f'stage-fixture-{key}.lock').open('w') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (template / 'ready').exists() and (template / 'arena.dat').is_file() and not fresh:
            return template, True
        directory = Path(tempfile.mkdtemp(prefix='stage-fixture-', dir=cache))
        print(f'Staging fixture {tag} ({key}): {directory}', flush=True)
        copy_template(base, directory / 'snap')
        source_code = (
            f'(#bind test_staged_fixture_mod (#module {module}))\n'
            f'(define test_staged_fixture_val (Pin (test_staged_fixture_mod:{entry} 0)))\n'
            '(print "TEST-RUN-DONE")\n'
        )
        code, complete, seconds = run_process(
            [wisp, '--file-root', str(source), 'snap', 'root', '_'],
            directory, source_code, timeout)
        log = (directory / 'out.log').read_text(errors='replace')
        if not verdict(log, code, complete)[0]:
            raise RuntimeError(f'staging fixture {tag} failed: {directory}/out.log')
        print(f'Fixture {tag} staged in {seconds:.1f}s', flush=True)
        prepared = directory / 'snap'
        (prepared / 'ready').write_text(key)
        (prepared / 'fixture').write_text(tag)
        with (cache / 'stage.lock').open('w') as publish_lock:
            fcntl.flock(publish_lock, fcntl.LOCK_EX)
            if template.exists():
                shutil.rmtree(template)
            prepared.rename(template)
            for old in cache.glob('template-fixture-*'):
                if old != template and (old / 'fixture').is_file() and (old / 'fixture').read_text() == tag:
                    shutil.rmtree(old, ignore_errors=True)
        shutil.rmtree(directory, ignore_errors=True)
    return template, False


SHARED_FOIL_FIXTURE = ('foil-test-cache', 'images')
SHARED_FOIL_ROOTS = [
    'stdlib/runtime',
    'tests/lain_fixture',
    'tests/lain_store',
    'test_fixtures/rex_example',
    'test_fixtures/weft_builder_tests',
]

# Baseline empirical weights (seconds on 4-vCPU CI) for LPT scheduling before
# local .check/timings.json history exists.
DEFAULT_WEIGHTS = {
    'foil-grove-boot-tests': 115.0,
    'foil-grove-boot-port-tests': 115.0,
    'foil-grove-backend-tests': 80.0,
    'foil-schemagen-tests': 75.0,
    'foil-grove-action-tests': 40.0,
    'foil-exec-tests': 40.0,
    'foil-builder-tests': 31.0,
    'foil-grove-norm-tests': 30.0,
    'foil-grove-role-tests': 30.0,
    'foil-grove-tree-tests': 26.0,
    'foil-new-env-visibility-tests': 24.0,
    'foil-grove-context-tests': 22.0,
    'foil-grove-sewn-tests': 20.0,
    'foil-publication-tests': 18.0,
    'foil-grove-stencil-tests': 16.0,
    'foil-bootstrap-tests': 15.0,
    'foil-bootstrap-library-tests': 15.0,
    'foil-env-integration-tests': 15.0,
    'foil-lain-tests': 10.0,
    'crypto-errors': 10.0,
    'foil-vocabulary-tests': 8.0,
    'foil-eden-tests': 7.0,
    'foil-json-tests': 6.0,
    'foil-lain-core-tests': 5.0,
    'shrine': 3.5,
    'foil-shrine-tests': 3.5,
    'foil-weft-layout-tests': 2.5,
    'foil-tyshow-tests': 3.0,
    'foil-rex-tests': 2.5,
    'foil-sept-layout-tests': 3.0,
    'foil-semidoc-layout-tests': 2.0,
    'foil:tests/gw_mesa': 45.0,
    'foil:tests/mesa_foot': 45.0,
    'foil:tests/mesa_run': 38.0,
    'foil:tests/http_foot': 8.0,
    'foil:tests/queries': 7.0,
    'foil:tests/weft': 6.0,
    'foil:tests/goo_runtime': 6.0,
    'foil:tests/grove_template': 6.0,
    'foil:tests/namespace': 5.0,
    'foil:tests/namespace_views': 5.0,
}


def load_timings():
    path = ROOT / '.check/timings.json'
    try:
        data = json.loads(path.read_text())
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def save_timings(results):
    path = ROOT / '.check/timings.json'
    try:
        data = load_timings()
        for r in results:
            if not r.get('passed'):
                continue
            secs = r.get('total_seconds', r.get('seconds', 0.0))
            if len(r.get('suites', [])) == 1:
                data[r['suites'][0]] = round(float(secs), 2)
            data[r['group']] = round(float(secs), 2)
        tmp = path.with_suffix('.json.tmp')
        tmp.write_text(json.dumps(data, indent=2, sort_keys=True) + '\n')
        tmp.replace(path)
    except OSError:
        pass


def default_jobs():
    return min(8, max(2, (os.cpu_count() or 2) // 2))


def _suite_weight(suite, timings):
    for key in (suite['name'], suite['target']):
        if key in timings:
            return float(timings[key])
    for key in (suite['name'], suite['target']):
        if key in DEFAULT_WEIGHTS:
            return float(DEFAULT_WEIGHTS[key])
    grp = suite['group']
    if grp != 'native' and grp in timings:
        return float(timings[grp])
    if grp != 'native' and grp in DEFAULT_WEIGHTS:
        return float(DEFAULT_WEIGHTS[grp])
    if suite['kind'] == 'command':
        return 60.0
    if suite['kind'] == 'native':
        return 1.5
    if suite['kind'] == 'docs':
        return 0.5
    return 10.0 if not suite.get('fast') else 2.0


def plan_work_items(selected, jobs, timings=None):
    """Group selected suites, weight-balance native shards, and sort LPT."""
    timings = timings or {}
    groups = {}
    for s in selected:
        groups.setdefault(s['group'], []).append(s)
    items = []
    for name, ss in groups.items():
        if name == 'native' and jobs > 1 and len(ss) > 1:
            shards = min(jobs, len(ss))
            buckets = [[] for _ in range(shards)]
            loads = [0.0] * shards
            ordered = sorted(ss, key=lambda s: (-_suite_weight(s, timings), s['name']))
            for suite in ordered:
                idx = min(range(shards), key=lambda i: (loads[i], len(buckets[i]), i))
                buckets[idx].append(dict(suite, group=f'native-{idx + 1}'))
                loads[idx] += _suite_weight(suite, timings)
            items.extend(b for b in buckets if b)
        elif (jobs > 1 and len(ss) > 1 and all(s['kind'] == 'reaver' for s in ss)
              and not all(s.get('fast') for s in ss)):
            for suite in ss:
                items.append([dict(suite, group=f'{name}-{suite["target"]}')])
        else:
            items.append(ss)

    def item_weight(ss):
        grp = ss[0]['group']
        if len(ss) == 1 and grp in timings:
            return float(timings[grp])
        return sum(_suite_weight(s, timings) for s in ss)

    items.sort(key=lambda ss: (-item_weight(ss), ss[0]['group']))
    return items


def plan_parallel_foil_items(selected, jobs, source, timings=None):
    """Cluster native Foil suites by import family above `vanes` for two-stage parallel builds.

    Dedicated shards run the heaviest suites immediately after the shared `vanes`
    spine compiles, while remaining suites are grouped by runtime subtree to
    minimize duplicate compilation across parallel shards.
    """
    timings = timings or {}
    native = [s for s in selected if s['group'] == 'native']
    other = [s for s in selected if s['group'] != 'native']
    items = plan_work_items(other, jobs, timings) if other else []
    if len(native) <= 1 or jobs <= 1:
        if native:
            items.extend(plan_work_items(native, jobs, timings))
        return items

    import foil_layers
    foil_root = Path(source) / 'foil'
    graph = {}
    for p in sorted(foil_root.rglob('*.foil')):
        mod = p.relative_to(foil_root).with_suffix('').as_posix()
        graph[mod] = [d for d, _ in foil_layers.imports(p.read_text())
                      if (foil_root / (d + '.foil')).is_file()]

    def dep_closure(mod):
        seen, stack = set(), [mod]
        while stack:
            cur = stack.pop()
            if cur in seen:
                continue
            seen.add(cur)
            stack.extend(graph.get(cur, ()))
        return seen

    vanes_closure = dep_closure('vanes')
    # Heavy suites get dedicated shards (up to jobs - 2 so lighter suites still fan out).
    ordered_heavy = sorted(native, key=lambda s: (-_suite_weight(s, timings), s['name']))
    max_solo = max(1, jobs - 2)
    solo = []
    rest = []
    for s in ordered_heavy:
        if len(solo) < max_solo and _suite_weight(s, timings) >= 15.0:
            solo.append(s)
        else:
            rest.append(s)

    clusters = {
        'btc_gw': [],
        'grove_goo': [],
        'reads_pres': [],
        'runtime_other': [],
        'core_only': [],
    }
    for s in rest:
        extra = dep_closure(s['target']) - vanes_closure - {s['target']}
        if any(m.startswith(('btc_', 'gw_')) for m in extra):
            clusters['btc_gw'].append(s)
        elif any(m.startswith(('stdlib/runtime/grove/', 'stdlib/runtime/goo/')) for m in extra):
            clusters['grove_goo'].append(s)
        elif any(m.startswith(('stdlib/runtime/reads/', 'stdlib/runtime/presentation/')) for m in extra):
            clusters['reads_pres'].append(s)
        elif any(m.startswith('stdlib/runtime') for m in extra):
            clusters['runtime_other'].append(s)
        else:
            clusters['core_only'].append(s)

    # Only split core_only (independent leaves above vanes, zero duplicate runtime
    # compilation). Keep runtime-family clusters cohesive so two shards never
    # redundantly compile the same runtime subtree.
    core_only = clusters.pop('core_only')
    non_empty = [ss for ss in clusters.values() if ss]
    core_slots = max(1, min(3, jobs - len(solo) - len(non_empty)))
    if core_only:
        ordered_core = sorted(core_only, key=lambda s: (-_suite_weight(s, timings), s['name']))
        buckets = [[] for _ in range(core_slots)]
        loads = [0.0] * core_slots
        for s in ordered_core:
            idx = min(range(core_slots), key=lambda i: (loads[i], len(buckets[i]), i))
            buckets[idx].append(s)
            loads[idx] += _suite_weight(s, timings)
        non_empty.extend(b for b in buckets if b)

    native_shards = [[s] for s in solo] + non_empty
    for idx, ss in enumerate(native_shards, 1):
        items.append([dict(s, group=f'native-{idx}') for s in ss])

    def item_weight(ss):
        return sum(_suite_weight(s, timings) for s in ss)

    items.sort(key=lambda ss: (-item_weight(ss), ss[0]['group']))
    return items


def run_group(suites, wisp, template, root, timeout, phase_timings=False,
              incremental=False, fresh_artifacts=False,
              prepared_artifact=None, staged_fixture=None,
              sync_from_spine=False, precloned_snap=False):
    started = time.perf_counter()
    if phase_timings:
        import test_phase_profile as timing
    directory = root / suites[0]['group']
    command_suite = suites[0]['kind'] == 'command'
    cache_info = None
    prepared = False
    pre_prepared = False
    snapshot_seconds = 0.0
    if command_suite:
        env = dict(os.environ, WISP=wisp, TEST_TEMPLATE=str(template),
                   TEST_SOURCE_ROOT=str(root / 'src'),
                   TEST_RUN_DIR=str(directory), PATH=str(Path(wisp).parent) + os.pathsep + os.environ.get('PATH', ''))
        code, complete, seconds = run_process([sys.executable, str(ROOT / suites[0]['target'])],
                                               directory, '', timeout, env)
        log = (directory / 'out.log').read_text(errors='replace')
        good = bool(code == 0 and complete and not ERROR.search(log)
                    and re.search(suites[0]['completion'], log, re.M))
        records = []
    else:
        copying = time.perf_counter()
        uses_shared_foil = any(tuple(s.get('fixture') or ()) == SHARED_FOIL_FIXTURE for s in suites)
        if precloned_snap and (directory / 'snap/arena.dat').is_file():
            pre_prepared = True
            cache_info = dict(prepared_artifact or {}, snapshot_copy_seconds=0.0)
            prepared = True
        elif prepared_artifact is not None and (all(s['kind'] in ('native', 'docs') for s in suites) or uses_shared_foil):
            pre_prepared = True
            if 'error' in prepared_artifact:
                cache_info = dict(prepared_artifact)
            else:
                import test_artifact_cache
                copy_s = test_artifact_cache.clone_prepared(prepared_artifact, directory / 'snap')
                cache_info = dict(prepared_artifact, snapshot_copy_seconds=copy_s)
                prepared = True
        elif incremental and all(s['kind'] in ('native', 'docs') for s in suites):
            import test_artifact_cache
            try:
                cache_info = test_artifact_cache.prepare(
                    wisp, template, root / 'src', [s['target'] for s in suites],
                    directory / 'snap', timeout, phase_timings, fresh_artifacts)
                prepared = True
            except RuntimeError as error:
                # Preserve ordinary adapter diagnostics on failed preparation.
                # Its execution snapshot is disposable, never a cache candidate.
                cache_info = dict(error=str(error), prepare_seconds=time.perf_counter() - copying)
                print(str(error), flush=True)
        if not prepared:
            copying = time.perf_counter()
            base_template = staged_fixture[1] if staged_fixture is not None else template
            copy_template(base_template, directory / 'snap')
        snapshot_seconds = cache_info['snapshot_copy_seconds'] if prepared else time.perf_counter() - copying
        lines = []
        # X_CHECK_TIER=P6 runs the suites under the optimizer tier worlds use (x/eden's default). The
        # default leaves the boot compiler in place.
        tier = os.environ.get('X_CHECK_TIER', '')
        if tier:
            if not re.fullmatch(r'P[1-6]', tier):
                raise ValueError('X_CHECK_TIER must be P1..P6')
            lines.extend(['(#bind test_tier (#module plangrm))', f'(Install test_tier:compile{tier})'])
        elif prepared and sync_from_spine:
            # Reinstall the already-loaded P6 optimizer on snapshot open (~1ms) so
            # parallel shard compilation and execution run under P6.
            lines.append('(Install fixture_tier:compileP6)')
        if any(s.get('entrypoint') for s in suites):
            lines.extend(['(#bind test_std (#module std))', '(#import test_std)'])
        if any(s['kind'] != 'reaver' for s in suites):
            if not prepared:
                lines.append('(#bind runner (#module foil-test-runner))')
            mods = '[' + ' '.join(rvr_string(s['target']) for s in suites) + ']'
            if prepared and sync_from_spine:
                lines.append(
                    f'(define shard_sync (Try (lambda (ignored) '
                    f'(Pin (fixture_builder:sync (Unpin fixture_cache) {mods}))) 0))'
                )
                lines.append(
                    f'(If (Eq 1 (Hd shard_sync)) '
                    f'(runner:run 0 {rvr_string(suites[0]["kind"])} {mods}) '
                    f'(runner:run-prepared (Unpin (_0 shard_sync)) {rvr_string(suites[0]["kind"])} {mods}))'
                )
            else:
                call = 'run-prepared (Unpin fixture_cache)' if prepared else 'run 0'
                lines.append(f'(runner:{call} {rvr_string(suites[0]["kind"])} {mods})')
        fixtures = {}
        fixture_calls = []
        for suite in suites:
            mod = rvr_string(suite['target'])
            if suite['kind'] == 'reaver':
                lines += [f'(print ("TEST" "start" {mod} "~:module" "~:" "~:"))',
                          f'(#bind {suite["target"]} (#module {suite["target"]}))']
                if suite.get('entrypoint'):
                    argument = '0'
                    if suite.get('fixture'):
                        fixture = tuple(suite['fixture'])
                        if fixture not in fixtures:
                            binding = f'test_fixture_{len(fixtures)}'
                            if fixture == SHARED_FOIL_FIXTURE:
                                expr = '(Unpin fixture_cache)' if prepared else '0'
                                fixture_calls.append(f'(define {binding} {expr})')
                            elif staged_fixture is not None and fixture == staged_fixture[0]:
                                fixture_calls.append(f'(define {binding} (Unpin test_staged_fixture_val))')
                            else:
                                module, entry = fixture
                                lines.append(f'(#bind {binding}_module (#module {module}))')
                                expression = f'({binding}_module:{entry} 0)'
                                if phase_timings:
                                    expression = timing.timed(expression, 'fixture.setup', rvr_string(module))
                                fixture_calls.append(f'(define {binding} {expression})')
                            fixtures[fixture] = binding
                        argument = fixtures[fixture]
                    call = (f'(test_std:assert-impl "{suite["target"]}" '
                            f'({suite["target"]}:{suite["entrypoint"]} {argument}))')
                    if phase_timings:
                        call = timing.timed(call, 'entrypoint.execute', mod, argument)
                    if suite.get('fixture'):
                        fixture_calls.extend([
                            f'(print ("TEST" "start" {mod} "~:module" "~:" "~:"))',
                            f'(define outcome (Try (lambda (ignored) {call}) 0))',
                            f'(If (Eq 1 (Hd outcome)) '
                            f'(Seq (print outcome) (print ("TEST" "error" {mod} "~:module" "~:passing entrypoint" "~:caught failure"))) '
                            f'(print ("TEST" "pass" {mod} "~:module" "~:" "~:")))'])
                        continue
                    lines.append(call)
                lines.append(f'(print ("TEST" "pass" {mod} "~:module" "~:" "~:"))')
        if fixture_calls:
            # Compiler products stay local to this call, outside snapshot state.
            lines.append('(define (test_fixture_run ignored)')
            lines.extend('  ' + call for call in fixture_calls)
            lines.extend(['  1)', '(test_fixture_run 0)'])
        if phase_timings:
            measured = ['(#bind test_measure (#module test-measure))',
                        timing.mark('begin', 'runtime.group', suites[0]['group'])]
            for line in lines:
                module = re.fullmatch(r'\(#bind [\w-]+ \(#module ([\w-]+)\)\)', line)
                if module:
                    measured.extend([timing.mark('begin', 'module.load', module[1]), line,
                                     timing.mark('end', 'module.load', module[1])])
                elif line.startswith(('(runner:run', '(If (Eq 1 (Hd shard_sync))')):
                    measured.append(timing.timed(line, 'suite.run', rvr_string(suites[0]['kind'])))
                else:
                    measured.append(line)
            lines = measured + [timing.mark('end', 'runtime.group', suites[0]['group'])]
        lines.append('(print "TEST-RUN-DONE")')
        run_args = ([wisp, '--file-root', str(root / 'src'), 'snap', 'root', '_'],
                    directory, '\n'.join(lines) + '\n', timeout)
        if prepared and sync_from_spine:
            run_env = dict(os.environ, PL_CODE_WARMUP=os.environ.get('PL_CODE_WARMUP', '1000'))
            code, complete, seconds = run_process(*run_args, env=run_env)
        else:
            code, complete, seconds = run_process(*run_args)
        log = report_log(directory / 'out.log')
        good, records = verdict(log, code, complete)
        # A legacy module may return control after a failed top-level form.
        # Attribute the uncaught error to that module, not a false PASS.
        matches = list(EVENT.finditer(log))
        for suite in suites:
            if suite['kind'] != 'reaver':
                continue
            start = None
            for i, record in enumerate(records):
                if record[1] != suite['target']:
                    continue
                if record[0] == 'start' and start is None:
                    start = matches[i].end()
                elif record[0] == 'pass' and start is not None:
                    error = ERROR.search(log, start, matches[i].start())
                    if error:
                        records[i] = ('error', record[1], record[2], 'passing module',
                                      log[error.start():error.start()+800])
        # A completely missing adapter output must never look green.
        good &= all(any(r[1] == s['target'] and r[0] != 'start' for r in records) for s in suites)
    # The REPL echoes a top-level print's result; nested prints do not.
    records = [r for i, r in enumerate(records) if i == 0 or r != records[i-1]]
    for suite in suites:
        if suite['kind'] == 'docs':
            path = root / 'src/foil' / (suite['target'] + '.foil')
            expected = len(re.findall(r"^\s*'\s*\?=", path.read_text(), re.M))
            actual = sum(r[1] == suite['target'] and r[0] != 'start' for r in records)
            if expected != actual:
                good = False
                print(f'  {suite["name"]}: expected {expected} example results, got {actual}', flush=True)
    if not good and not any(r[0] not in ('start', 'pass') for r in records):
        error = ERROR.search(log)
        detail = log[error.start():error.start()+1200] if error else ('timeout' if not complete else 'missing results/completion or process failure')
        print('  ' + detail, flush=True)
    locations = {}
    for suite in suites:
        path = root / 'src/foil' / (suite['target'] + '.foil')
        if suite['kind'] != 'docs':
            continue
        by_text = {}
        for number, line in enumerate(path.read_text().splitlines(), 1):
            if re.match(r"^\s*'\s*\?=", line):
                by_text.setdefault(line.lstrip().removeprefix("'").strip(), []).append(number)
        for _, mod, name, _, _ in records:
            key = mod + ':' + name
            text = name.partition(': ')[2]
            if mod == suite['target'] and key not in locations and by_text.get(text):
                locations[key] = str(path) + ':' + str(by_text[text].pop(0))
    result = dict(group=suites[0]['group'], passed=bool(good), seconds=round(seconds, 3),
                  completed=complete, returncode=code, suites=[s['name'] for s in suites],
                  records=records, locations=locations, log=str(directory / 'out.log'))
    if cache_info is not None:
        result['artifact_cache'] = cache_info
        # Internal validation failures must not silently pass via the fallback.
        if 'error' in cache_info:
            good = result['passed'] = False
    if phase_timings:
        phases = dict(snapshot_copy_seconds=snapshot_seconds, process_seconds=seconds, runtime=[])
        try:
            if not command_suite:
                phases['runtime'] = timing.parse(log)
                if phases['runtime'][0]['seconds'] > seconds + .05:
                    raise ValueError('Runtime phases exceed worker process duration')
                phases['process_other_seconds'] = seconds - phases['runtime'][0]['seconds']
        except ValueError as error:
            good = False
            result['passed'] = False
            phases['error'] = str(error)
            print(f'Test timing validation failed: {error}', flush=True)
        phases['group_seconds'] = time.perf_counter() - started
        phases['preparation_seconds'] = 0 if pre_prepared else (cache_info or {}).get('prepare_seconds', 0)
        phases['preparation_runtime'] = [] if pre_prepared else (cache_info or {}).get('runtime', [])
        phases['host_other_seconds'] = phases['group_seconds'] - seconds - snapshot_seconds - phases['preparation_seconds']
        result['phases'] = phases
        timing.save(directory, phases)
    result['total_seconds'] = time.perf_counter() - started
    (directory / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
    if good and not command_suite:
        # Retain frozen sources, inputs and diagnostics, not successful workers'
        # disposable arenas. The compiler template remains reusable.
        shutil.rmtree(directory / 'snap')
    description = f'{result["total_seconds"]:.1f}s'
    if prepared and not pre_prepared:
        description += f'; {cache_info["compiled"]} modules compiled, {cache_info["artifacts"]} cached'
    print(f'{"PASS" if good else "FAIL"} {result["group"]} ({description}) — {result["log"]}', flush=True)
    for status, mod, name, want, got in records:
        if status not in ('start', 'pass'):
            location = locations.get(mod + ':' + name, mod)
            print(f'  {status}: {location} {name}\n    expected: {want}\n    actual:   {got}', flush=True)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('suites', nargs='*', help='suite names, group names, foil, or doctests')
    parser.add_argument('--list', action='store_true')
    parser.add_argument('--fast', action='store_true')
    parser.add_argument('--fresh', action='store_true')
    parser.add_argument('--no-incremental', action='store_true',
                        help='Compile Foil fixtures/doctests in every worker, bypassing artifact reuse.')
    parser.add_argument('--affected', action='store_true',
                        help='Run only Foil native/doctest suites whose modules were dirty in foil-incremental.')
    parser.add_argument('--phase-timings', action='store_true',
                        help='Time frozen worker phases; command suites have host timings only.')
    parser.add_argument('--jobs', type=int, default=default_jobs())
    parser.add_argument('--timeout', type=float, help='override group/staging timeout in seconds')
    args = parser.parse_args()
    if args.jobs < 1 or args.timeout is not None and args.timeout <= 0:
        parser.error('jobs and timeout must be positive')
    if args.affected and args.no_incremental:
        parser.error('--affected requires incremental artifact preparation')
    suites = inventory()
    if args.list:
        for s in suites:
            print(f'{s["name"]:40} {s["group"]:14} {s["category"]:13} '
                  + ('default' if s['enabled'] else 'excluded: ' + s['reason']))
        return 0
    selected = []
    if args.suites:
        for choice in args.suites:
            matches = [s for s in suites if choice == s['name']
                       or s['enabled'] and (choice == s['group']
                           or choice == 'foil' and s['kind'] == 'native')]
            if not matches:
                parser.error('unknown suite/group: ' + choice)
            selected.extend(s for s in matches if s not in selected)
    elif args.affected:
        selected = [s for s in suites if s['enabled'] and s['kind'] in ('native', 'docs')]
    else:
        selected = [s for s in suites if s['enabled'] and (s['fast'] or not args.fast)]
    wisp = os.environ.get('WISP') or shutil.which('wisp') or str(ROOT / 'wisp')
    wisp = str(Path(wisp).resolve())
    if not os.access(wisp, os.X_OK):
        parser.error('wisp unavailable; enter the dev shell or set WISP=/path/to/wisp')
    (ROOT / '.check').mkdir(exist_ok=True)
    root = Path(tempfile.mkdtemp(prefix='run-', dir=ROOT / '.check'))
    started = time.monotonic()
    compiler = stage(wisp, args.fresh, args.timeout or 900)
    staged_seconds = time.monotonic() - started
    # Modules load lazily, sometimes minutes into a group. Preserve one source
    # revision for all runtime groups while work continues in the checkout.
    copying = time.monotonic()
    copy_tree(ROOT / 'src', root / 'src')
    source_copy_seconds = time.monotonic() - copying
    instrumenting = time.monotonic()
    if args.phase_timings:
        from test_phase_profile import instrument
        instrument(root / 'src')
    instrumentation_seconds = time.monotonic() - instrumenting
    timings = load_timings()
    work_items = plan_work_items(selected, args.jobs, timings)
    prepared_artifact = None
    uses_shared_foil = any(tuple(s.get('fixture') or ()) == SHARED_FOIL_FIXTURE for s in selected)
    foil_targets = sorted({s['target'] for s in selected if s['kind'] in ('native', 'docs')}
                          | (set(SHARED_FOIL_ROOTS) if uses_shared_foil else set()))
    fixture_names = ([] if args.no_incremental or args.phase_timings else
                     sorted({tuple(s['fixture']) for ss in work_items for s in ss
                             if s.get('fixture') and tuple(s['fixture']) != SHARED_FOIL_FIXTURE}))
    staged_fixtures = {}
    parallel_foil = False
    if (not args.no_incremental and not args.affected and not uses_shared_foil
            and args.jobs >= 2 and len(foil_targets) >= 16
            and sum(1 for ss in work_items if all(s['kind'] in ('native', 'docs') for s in ss)) >= 2):
        import test_artifact_cache
        parallel_foil = test_artifact_cache.needs_parallel_build(
            wisp, compiler, root / 'src', foil_targets, args.fresh)
    if parallel_foil:
        work_items = plan_parallel_foil_items(selected, args.jobs, root / 'src', timings)
    if (not args.no_incremental and foil_targets) or fixture_names:
        def prep_foil():
            import test_artifact_cache
            prep_start = time.perf_counter()
            targets_to_prep = ['vanes'] if parallel_foil else foil_targets
            try:
                info = test_artifact_cache.prepare(
                    wisp, compiler, root / 'src', targets_to_prep, None,
                    args.timeout or 1800, args.phase_timings, args.fresh)
                hit_label = 'cache hit' if info['hit'] else f'{info["compiled"]} compiled'
                prefix = 'Spine' if parallel_foil else 'Artifacts'
                print(f'{prefix}: {info["prepare_seconds"]:.1f}s '
                      f'({hit_label}, {info["artifacts"]} cached)', flush=True)
                return info
            except RuntimeError as error:
                print(str(error), flush=True)
                return dict(error=str(error), prepare_seconds=time.perf_counter() - prep_start)

        def prep_fixture(fixture):
            fixture_template, hit = stage_fixture(
                wisp, compiler, root / 'src', fixture, args.timeout or 900, args.fresh)
            if hit:
                print(f'Fixture {fixture[0]}:{fixture[1]}: cache hit', flush=True)
            return fixture, fixture_template

        with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, min(args.jobs, 1 + len(fixture_names)))) as prep_pool:
            foil_future = prep_pool.submit(prep_foil) if (not args.no_incremental and foil_targets) else None
            fixture_futures = [prep_pool.submit(prep_fixture, fx) for fx in fixture_names]
            if foil_future is not None:
                prepared_artifact = foil_future.result()
            for f in fixture_futures:
                fx, tmpl = f.result()
                staged_fixtures[fx] = tmpl
    if parallel_foil and (prepared_artifact is None or 'error' in prepared_artifact):
        parallel_foil = False
    if args.affected and prepared_artifact is not None and 'error' not in prepared_artifact:
        dirty = set(prepared_artifact.get('dirty', []))
        filtered = [s for s in selected if s['kind'] not in ('native', 'docs') or s['target'] in dirty]
        skipped = len(selected) - len(filtered)
        print(f'Affected: running {len(filtered)} suites ({len(dirty)} dirty modules, {skipped} unchanged skipped)',
              flush=True)
        work_items = plan_work_items(filtered, args.jobs, timings)
    phases = {'compiler_seconds': round(time.monotonic() - started, 3), 'jobs': args.jobs}
    if prepared_artifact is not None:
        phases['artifact_prepare_seconds'] = round(prepared_artifact.get('prepare_seconds', 0), 3)
    if parallel_foil:
        phases['parallel_foil_build'] = True
    if args.phase_timings:
        phases = dict(compiler_seconds=staged_seconds, source_copy_seconds=source_copy_seconds,
                      instrumentation_seconds=instrumentation_seconds, jobs=args.jobs)
        if prepared_artifact is not None:
            phases['artifact_prepare_seconds'] = prepared_artifact.get('prepare_seconds', 0)
            phases['artifact_runtime'] = prepared_artifact.get('runtime', [])
        if parallel_foil:
            phases['parallel_foil_build'] = True
    (root / 'phases.json').write_text(json.dumps(phases, indent=2) + '\n')
    print('Setup: ' + json.dumps({k: v for k, v in phases.items() if k != 'artifact_runtime'}), flush=True)
    print('Results: ' + str(root), flush=True)
    precloned_groups = set()
    warm_cancel = None
    warm_thread = None
    if parallel_foil:
        import test_artifact_cache
        # Pre-clone the committed spine snapshot into every Foil shard (~1ms each)
        # before starting opportunistic full-arena warm-up so shards never block on LOCK_EX.
        for ss in work_items:
            if all(s['kind'] in ('native', 'docs') for s in ss):
                dest = root / ss[0]['group'] / 'snap'
                test_artifact_cache.clone_prepared(prepared_artifact, dest)
                precloned_groups.add(ss[0]['group'])
        if args.jobs >= 4:
            warm_cancel = threading.Event()
            def warm_full_arena():
                try:
                    info = test_artifact_cache.prepare(
                        wisp, compiler, root / 'src', foil_targets, None,
                        args.timeout or 1800, args.phase_timings, False, cancel_event=warm_cancel)
                    if not info.get('cancelled'):
                        print(f'Artifacts (background): {info["prepare_seconds"]:.1f}s '
                              f'({info["compiled"]} compiled, {info["artifacts"]} cached)', flush=True)
                except RuntimeError:
                    pass
            warm_thread = threading.Thread(target=warm_full_arena, daemon=True)
            warm_thread.start()
    try:
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            def submit_item(ss):
                fixture_arg = None
                if len({tuple(s['fixture']) for s in ss if s.get('fixture')}) == 1:
                    fx = next(tuple(s['fixture']) for s in ss if s.get('fixture'))
                    if fx in staged_fixtures:
                        fixture_arg = (fx, staged_fixtures[fx])
                is_foil_shard = all(s['kind'] in ('native', 'docs') for s in ss)
                needs_foil_arena = (is_foil_shard
                                    or any(tuple(s.get('fixture') or ()) == SHARED_FOIL_FIXTURE for s in ss))
                return pool.submit(
                    run_group, ss, wisp, compiler, root,
                    args.timeout or max(s['timeout'] for s in ss),
                    phase_timings=args.phase_timings,
                    incremental=not args.no_incremental,
                    fresh_artifacts=args.fresh,
                    prepared_artifact=prepared_artifact if needs_foil_arena else None,
                    staged_fixture=fixture_arg,
                    sync_from_spine=parallel_foil and is_foil_shard,
                    precloned_snap=ss[0]['group'] in precloned_groups)
            futures = [submit_item(ss) for ss in work_items]
            results = [f.result() for f in futures]
    finally:
        if warm_cancel is not None:
            warm_cancel.set()
        if warm_thread is not None:
            warm_thread.join(timeout=10)
    if not parallel_foil:
        save_timings(results)
    (root / 'results.json').write_text(json.dumps(results, indent=2) + '\n')
    return int(not all(r['passed'] for r in results))


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (ValueError, RuntimeError, OSError) as e:
        sys.exit(str(e))

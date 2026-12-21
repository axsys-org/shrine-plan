"""Live core replacement, retained history, and atomic failure regressions.

Runs an isolated checkout and world; never edits the developer's source files.
Requires WISP and permission to bind loopback listeners.
--split-runtime and --split-stdlib reconstruct monoliths before boot, then
introduce the current component files during the first live replacement.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time
import urllib.request
import urllib.error

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'x'))
from mount_tools import wire_request


def port():
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        return sock.getsockname()[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', choices=['P1', 'P2', 'P3', 'P4', 'P5', 'P6', 'none'], default='P6')
    parser.add_argument('--split-runtime', action='store_true')
    parser.add_argument('--split-stdlib', action='store_true')
    args = parser.parse_args()
    work = Path(tempfile.mkdtemp(prefix='core-reload-live-', dir=ROOT / '.check'))
    checkout = work / 'checkout'
    checkout.mkdir()
    for name in ('src', 'x', 'slots'):
        shutil.copytree(ROOT / name, checkout / name, ignore=shutil.ignore_patterns('__pycache__'))
    shutil.copy2(ROOT / 'test-inventory.json', checkout / 'test-inventory.json')
    (checkout / '.check').symlink_to(ROOT / '.check', target_is_directory=True)
    mount = checkout / 'extras/mounts/probe'
    mount.mkdir(parents=True)
    (mount / 'mount.json').write_text(json.dumps(dict(
        version=1, name='probe', dependencies=[], modules={'apps/probe/main': 'main.foil'},
        grove=[], assets={}, files={}, roots=[['lib', 'apps/probe/main']], tests={}, host='host.py',
        http={'module': 'apps/probe/main', 'entry': ['probe', 'http']}, routes=['/probe'],
        publish={'module': 'apps/probe/main', 'entry': ['probe', 'publish']},
        activate={'module': 'apps/probe/main', 'entry': ['probe', 'activate']},
        install={'module': 'apps/probe/main', 'entry': ['probe', 'install']})))
    (mount / 'host.py').write_text(
        'def scan(root, bag):\n'
        '    if (root / "scan-failure").exists():\n'
        '        raise OSError("Probe scan unavailable")\n')
    (mount / 'main.foil').write_text(r'''~~ next
-* '/stdlib/runtime

 + probe
   + reject_publication
     ^ bool
     ./false
   + count
     \ key=iota state=namespace
     ^ nat
     | (sovereign_peek_value [state.self 'user key] state).fil.fall(myth/new).nat_at('/value 0)
   + bump
     \ key=iota state=namespace
     ^ either[pail namespace]
     ? (grove_install/change [state.self 'user key]
         (writ/make (myth/sing '/value (pails/n (probe/count key state).inc))) state)
       > {./err why=_} (./err (pails/q why))
       > {./ok next=_} (./ok next)
   + publish
     \ home=path manifest=str state=namespace
     ^ either[str namespace]
     > {./ok next=_} (probe/bump 'publications state) (./err "Cannot record publication")
     ? probe/reject_publication (./err "Publication hook rejected candidate")
     | ./ok next
   + activate
     \ state=namespace
     ^ either[pail namespace]
     ? (not (eq (probe/count 'publications state) 1)) (./err (pails/t "Publication must precede activation"))
     | probe/bump 'activations state
   + install
     \ home=path state=namespace
     ^ either[pail namespace]
     ? (not (eq (probe/count 'activations state) 1)) (./err (pails/t "Activation must run exactly once before installation"))
     | probe/bump 'installations state
   + hooks
     \ state=namespace
     ^ {* nat str}
     = keys=row[iota] ['publications 'activations 'installations]
     (* 200 (str/join ":" keys.map((\ key=iota (probe/count key state).show))))
   + services
     \ state=namespace
     ^ {* nat str}
     > {./some service=_} (compiler_services/get state) (* 500 "Missing compiler services")
     ? (maybe/is_some (sovereign_peek_value [state.self 'weft 'goo_documentation_reader] state).fil)
       (* 500 "Headless boot installed documentation adapter")
     ? (maybe/is_some (sovereign_peek_value (goo_value/compiler_path state.self) state).fil)
       (* 500 "Headless boot installed value adapter")
     = target=path [state.self 'lib 'apps 'probe 'main 'probe 'reject_publication]
       card (sovereign_peek_value target state).fil.fall(myth/new)
     > {./some image=_} (compiler_services/artifact service.slots card) (* 500 "Missing probe artifact")
     = inspect service.inspect
       evaluate service.evaluate
     > {./some metadata=_} (inspect image target) (* 500 "Missing definition metadata")
     = {* source=_ kind=_} metadata
     ? (not (and source.len kind.len)) (* 500 "Empty definition metadata")
     ? (maybe/is_some (inspect image [state.self 'missing])) (* 500 "Unknown definition inspected")
     ? (not (either/is_err (evaluate ./none "undefined_compiler_service_test_name"))) (* 500 "Invalid expression accepted")
     > {./ok value=_} (evaluate (./some image) "(pails/b probe/reject_publication)") (* 500 "Artifact evaluation failed")
     > flag=pails/b value (* 500 "Wrong artifact evaluation type")
     ? flag.b (* 500 "Wrong artifact evaluation")
     > {./ok value=_} (evaluate ./none "(pails/n read_fuel)") (* 500 "Default evaluation failed")
     > number=pails/n value (* 500 "Wrong default evaluation type")
     (* 200 number.n.show)
   + read
     \ target=path version=nat state=namespace
     ^ {* nat str}
     > {./known tree=_} (sovereign_value ./x version target state) (* 404 "missing")
     (* 200 (tree.fil.fall(myth/new).nat_at('/value 0)).show)
   + typed
     \ target=path version=nat state=namespace
     ^ {* nat str}
     > {./known tree=_} (sovereign_value ./x version target state) (* 404 "missing")
     > {./some record=_} tree.fil (* 500 "missing record")
     > {./some text=_} record.get('/json) (* 500 "missing json")
     > value=json/str text (* 500 "json identity changed")
     > {./some finding=_} record.get('/lint) (* 500 "missing lint")
     > diag=lint/diag finding (* 500 "lint identity changed")
     > {./some template_value=_} record.get('/template) (* 500 "missing template")
     > template=grove_template template_value (* 500 "template identity changed")
     ? (not (eq template.version 1)) (* 500 "template value changed")
     > {./some route_value=_} record.get('/route) (* 500 "missing route")
     > route=goo/route route_value (* 500 "route identity changed")
     ? (not (equal route.name "kept")) (* 500 "route value changed")
     > {./some lore_value=_} record.get('/lore) (* 500 "missing compiler lore")
     > doc=lore lore_value (* 500 "lore identity changed")
     ? (not (equal doc.head "kept")) (* 500 "compiler lore value changed")
     (* 200 value.s.cat(diag.message))
   + hand
     ^ command_hand/grant
     | command_hand/grant
       \ input=pail state=namespace
       > number=pails/n input (* state 400 "Expected number")
       = target=path [state.self 'user 'hand_value]
       > {./ok first=_} (grove_install/change target
           (writ/make (myth/sing '/value number)) state)
         (* state 409 "First write failed")
       = value (sovereign_peek_value target first).fil.fall(myth/new)
         next_number value.nat_at('/value 0).inc
       > {./ok next=_} (grove_install/change target
           (writ/poke (myth/sing '/value (pails/n next_number))) first)
         (* state 409 "Second write failed")
       (* next 200 (str/cat_all [next_number.show ":" read_fuel.show]))
   + http
     \ files=row[{* str nat}] state=namespace
     ^ http_foot/config
     = target=path [state.self 'user 'kept]
       route
         \ request=http_foot/request now=nat
         ^ http_foot/action
         ? (equal request.target "/probe/services")
           | http_foot/json_snapshot probe/services
         ? (equal request.target "/probe/hooks")
           | http_foot/json_snapshot probe/hooks
         ? (equal request.target "/probe/hand")
           | ./invoke '/apps/probe/main/probe/hand
             (pails/n (nat/parse request.body).fall(0))
         ? (equal request.target "/probe/hand-read")
           | http_foot/json_snapshot (probe/read [state.self 'user 'hand_value] 0)
         ? (equal request.method "POST")
           = r0 (myth/sing '/value (pails/n (nat/parse request.body).fall(0)))
             r1 r0.put('/json (json/str "json"))
             r2 r1.put('/lint (lint/diag rex/zero_span "rule" "warning" "lint"))
             r3 r2.put('/template (grove_template 1 row[{* path myth}]/empty))
             r4 r3.put('/route (goo/route "kept" row[{* str path}]/empty row[iota]/empty))
             record r4.put('/lore (lore "kept" row[str]/empty row[{* str str}]/empty))
             fin
               \ reply=feet/result/committed
               ^ http_foot/action
               | ./reply (http_driver/response (? reply.err.is_some 409 200) "written")
             cmds=row[foot_command] [(task/vine target (writ/make record))]
           | ./commit ./none cmds fin
         ? (equal request.target "/probe/typed")
           | http_foot/json_snapshot (probe/typed target 0)
         ? (equal request.target "/probe/typed-history")
           | http_foot/json_snapshot (probe/typed target 1)
         ? (equal request.target "/probe/fuel")
           | ./reply (http_driver/response 200 read_fuel.show)
         | http_foot/json_snapshot (probe/read target (? (equal request.target "/probe/history") 1 0))
     | http_foot/add_routes [(http_foot/route "/probe" route)] http_foot/empty
''')
    types = checkout / 'src/foil/types.foil'
    types.write_text(types.read_text() + '\n + reload_fixture\n   @ value=nat\n')
    split = args.split_stdlib
    split_runtime = args.split_runtime
    foil = checkout / 'src/foil'
    split_sources = {}
    if split or split_runtime:
        split_sources = {path.relative_to(foil).as_posix(): path.read_text()
                         for path in (foil / 'stdlib').rglob('*.foil')}
        split_sources['modules.tsv'] = (foil / 'modules.tsv').read_text()
    if split_runtime:
        # Reconstruct the pre-extraction shape from the same declarations.
        # Boot and store typed values before introducing the component files.
        parts = [line.split('\t')[0] for line in split_sources['modules.tsv'].splitlines()
                 if line.startswith('stdlib/runtime/')]
        monolith = '- vanes\n- stdlib/json [at=json_source]\n\n'
        for name in parts:
            source = split_sources[name + '.foil']
            monolith += re.sub(r'^- .*\n', '', source, flags=re.MULTILINE).lstrip() + '\n'
            (foil / (name + '.foil')).unlink()
        (foil / 'stdlib/runtime.foil').write_text(monolith)
        (foil / 'modules.tsv').write_text('\n'.join(line for line in
            (foil / 'modules.tsv').read_text().splitlines()
            if not line.startswith('stdlib/runtime/')) + '\n')
    if split:
        base = split_sources['stdlib/base.foil']
        for name in ('json', 'rex', 'lint'):
            base = base.replace(f'- stdlib/{name}\n', '')
        section = lambda name: split_sources[f'stdlib/{name}.foil'].split(
            f"' --- {name} ---", 1)[1]
        base = base.replace("' --- shrine_types ---",
            "' --- json ---" + section('json') + "' --- shrine_types ---", 1)
        base = base.replace("' --- path_segments ---",
            "' --- rex ---" + section('rex') + "' --- lint ---" + section('lint')
            + "' --- path_segments ---", 1)
        (foil / 'stdlib/base.foil').write_text(base)
        for path in (foil / 'stdlib').rglob('*.foil'):
            text = path.read_text()
            rewritten = text.replace('- stdlib/json [at=json_source]', '- stdlib/base [at=json_source]')
            if rewritten != text:
                path.write_text(rewritten)
        (foil / 'modules.tsv').write_text('\n'.join(line for line in
            (foil / 'modules.tsv').read_text().splitlines()
            if not line.startswith(('stdlib/json\t', 'stdlib/rex\t', 'stdlib/lint\t'))) + '\n')
        for name in ('json', 'rex', 'lint'):
            (foil / f'stdlib/{name}.foil').unlink()
    http_port, wire_port = port(), port()
    while http_port == wire_port:
        wire_port = port()
    env = dict(os.environ, _EDEN_NIX_ROOT=str(checkout))
    log_path = work / 'launcher.log'
    print(f'Live reload validation: {work}', flush=True)
    with log_path.open('w') as log:
        child = subprocess.Popen([sys.executable, str(checkout / 'x/eden'), '--mount', 'probe',
            '--port', str(http_port), '--wire-port', str(wire_port), '--compiler', args.compiler,
            '--startup-timeout', '1800', '--request-timeout', '1800'],
            env=env, stdout=log, stderr=log, start_new_session=True)
        try:
            deadline = time.monotonic() + 1800
            while 'Foil editor wire:' not in log_path.read_text():
                assert child.poll() is None, log_path.read_text()[-10000:]
                assert time.monotonic() < deadline, log_path.read_text()[-10000:]
                time.sleep(.25)
            def http(path, value=None, status=200):
                request = urllib.request.Request(f'http://127.0.0.1:{http_port}/probe/{path}',
                    None if value is None else str(value).encode())
                try:
                    response = urllib.request.urlopen(request, timeout=60)
                except urllib.error.HTTPError as error:
                    response = error
                with response:
                    assert response.status == status, response.read().decode()
                    return response.read().decode()
            runtime_log = Path(re.search(r'^Compiling Eden\. Log: (.+)$', log_path.read_text(), re.M)[1])
            def hooks():
                return tuple(map(int, http('hooks').split(':')))
            def reload(ok, unchanged=False):
                before_hooks = hooks()
                offset = runtime_log.stat().st_size
                started = time.monotonic()
                result = wire_request({'op': 'core/reload'}, wire_port, 1800)
                print('reload', round(time.monotonic() - started, 1), result, flush=True)
                assert bool(result.get('ok')) == ok, result
                assert child.poll() is None
                expected = (before_hooks[0] + 1, 1, before_hooks[2] + 1) if ok else before_hooks
                assert hooks() == expected, (hooks(), expected)
                assert http('services') == http('fuel')
                if unchanged:
                    with runtime_log.open('rb') as raw:
                        raw.seek(offset)
                        excerpt = raw.read().decode(errors='replace')
                    assert re.search(r'^\("CORE-RELOAD"\s+0\s+', excerpt, re.M), excerpt[-4000:]
            def retained():
                assert http('latest') == '84'
                assert http('history') == '42'
                assert http('typed') == 'jsonlint'
                assert http('typed-history') == 'jsonlint'
                assert http('hand-read') == '42'
            assert http('fuel') == '32768'
            assert hooks() == (1, 1, 1), hooks()
            assert http('services') == '32768'
            print('HTTP route ready', flush=True)
            assert http('hand', 41) == '42:32768'
            print('Published hand committed sequential writes', flush=True)
            http('latest', 42)
            print('First write committed', flush=True)
            http('latest', 84)
            retained()
            assert http('fuel') == '32768'
            reload(True, unchanged=True)
            retained()
            print('Unchanged core reload retained history: PASS', flush=True)
            # Fail inside the host scan, after wire preflight. Even with an
            # earlier good snapshot, the candidate must fail atomically.
            unavailable = mount / 'scan-failure'
            unavailable.touch()
            try:
                reload(False)
                retained()
            finally:
                unavailable.unlink()
            reload(True, unchanged=True)
            retained()
            print('Scan failure rejected candidate; repaired scan recovered: PASS', flush=True)
            source = mount / 'main.foil'
            good = source.read_text()
            bad = good.replace('     ^ bool\n     ./false', '     ^ bool\n     ./true', 1)
            assert bad != good
            before_hooks = hooks()
            source.write_text(bad)
            scanned = wire_request({'op': 'mount/reload', 'mount': 'probe'}, wire_port, 1800)
            assert not scanned['ok'] and not scanned['reloaded'][0]['ready'], scanned
            assert hooks() == before_hooks, (hooks(), before_hooks)
            retained()
            # The same valid Foil hook must reject an isolated core candidate.
            reload(False)
            retained()
            source.write_text(good)
            scanned = wire_request({'op': 'mount/reload', 'mount': 'probe'}, wire_port, 1800)
            assert scanned['ok'] and scanned['reloaded'][0]['ready'], scanned
            # Returning to the last good input reuses its publication.
            assert hooks() == before_hooks, (hooks(), before_hooks)
            source.write_text(good + '\n + hook_revision\n   ^ nat\n   1\n')
            scanned = wire_request({'op': 'mount/reload', 'mount': 'probe'}, wire_port, 1800)
            assert scanned['ok'] and scanned['reloaded'][0]['ready'], scanned
            assert hooks() == (before_hooks[0] + 1, 1, before_hooks[2]), hooks()
            retained()
            print('Mount hook ordering, scan publication and atomic rejection: PASS', flush=True)
            if split or split_runtime:
                for name, text in split_sources.items():
                    (checkout / 'src/foil' / name).write_text(text)
                print('Restored split sources and module inventory', flush=True)
            core = checkout / 'src/foil/namespace.foil'
            original = core.read_text()
            core.write_text(original.replace('\n   32768\n', '\n   32769\n'))
            runtime = checkout / 'src/foil/stdlib/runtime/helm.foil'
            runtime_before = runtime.read_text()
            marker = '     | not (:/protected state).any(\\ root=path pith_prefix(root target))'
            assert runtime_before.count(marker) == 1
            runtime.write_text(runtime_before.replace(marker,
                "     ? (equal[path] target [state.self 'user 'kept]) ./false\n" + marker))
            reload(True)
            retained()
            assert http('hand', 41) == '42:32769'
            assert http('fuel') == '32769'
            http('latest', 999, status=409)
            retained()
            print('Changed helm behavior and retained history: PASS', flush=True)
            reload(True, unchanged=True)
            retained()
            assert http('fuel') == '32769'
            http('latest', 999, status=409)
            # Compilation failure cannot partially publish or change active routes.
            core.write_text(original + '\n + broken\n   ^ nat\n   (unknown_function 1)\n')
            reload(False)
            retained()
            assert http('fuel') == '32769'
            # A shape change is rejected despite being valid Foil.
            core.write_text(original)
            types = checkout / 'src/foil/types.foil'
            before = types.read_text()
            types.write_text(before.replace(' + reload_fixture\n   @ value=nat',
                ' + reload_fixture\n   @ value=nat extra=nat'))
            reload(False)
            retained()
            types.write_text(before)
            # A dependent mount failure rolls back the prepared core too.
            source = mount / 'main.foil'
            good = source.read_text()
            source.write_text(good + '\n + bad\n   ^ nat\n   (unknown_function 1)\n')
            reload(False)
            retained()
            assert http('fuel') == '32769'
            source.write_text(good)
            runtime.write_text(runtime_before)
            reload(True)
            retained()
            assert http('fuel') == '32768'
            reload(True, unchanged=True)
            retained()
            http('latest', 126)
            assert http('latest') == '126'
            assert http('history') == '42'
            print('CORE-RELOAD-LIVE-PASS', flush=True)
        finally:
            if child.poll() is None:
                os.killpg(child.pid, signal.SIGTERM)
            try:
                child.wait(timeout=15)
            except subprocess.TimeoutExpired:
                os.killpg(child.pid, signal.SIGKILL)
                child.wait()


if __name__ == '__main__':
    main()

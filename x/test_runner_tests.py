"""Failure-path tests for the gate; run with python3 x/test_runner_tests.py."""
import os
import json
import shutil
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path
import sys

import test_runner as runner


class ProtocolTests(unittest.TestCase):
    def test_worker_arenas_retained_only_on_failure(self):
        for passed in (True, False):
            with self.subTest(passed=passed), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                template = root / 'template'
                template.mkdir()
                (template / 'arena.dat').write_bytes(b'compiler fixture')
                suite = dict(name='example', kind='reaver', target='example', group='worker')
                def execute(_command, directory, _source, _timeout):
                    status = 'pass' if passed else 'error'
                    (directory / 'out.log').write_text(
                        f'("TEST" "{status}" "example" "~:module" "~:" "~:")\n'
                        + runner.DONE + '\n')
                    return 0, True, 0.0
                with patch.object(runner, 'run_process', execute):
                    result = runner.run_group([suite], 'wisp', template, root, 1)
                self.assertEqual(result['passed'], passed)
                self.assertEqual((root / 'worker/snap').exists(), not passed)
                self.assertTrue((root / 'worker/result.json').exists())
                self.assertTrue((root / 'worker/out.log').exists())
                self.assertEqual((template / 'arena.dat').read_bytes(), b'compiler fixture')

    def test_shared_fixture_is_built_once_and_passed_to_each_entrypoint(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            suites = [dict(name=name, kind='reaver', target=name, group='exec',
                           entrypoint='check', fixture=['fixture', 'create'])
                      for name in ['first', 'second']]
            captured = []
            def copy(_source, target):
                target.mkdir(parents=True)
            def execute(_command, directory, source, _timeout):
                captured.append(source)
                (directory / 'out.log').write_text(
                    ''.join(f'("TEST" "pass" "{suite["name"]}" "~:module" "~:" "~:")\n'
                            for suite in suites) + runner.DONE + '\n')
                return 0, True, 0.0
            with patch.object(runner, 'copy_template', copy), \
                 patch.object(runner, 'run_process', execute):
                runner.run_group(suites, 'wisp', root, root, 1)
            source = captured[0]
            self.assertEqual(source.count('(test_fixture_0_module:create 0)'), 1)
            self.assertIn('(#module fixture)', source)
            self.assertIn('(first:check test_fixture_0)', source)
            self.assertIn('(second:check test_fixture_0)', source)
            self.assertLess(source.index('(define (test_fixture_run ignored)'),
                            source.index('(define test_fixture_0'))
            self.assertLess(source.index('(#bind first'),
                            source.index('(define test_fixture_0'))

    def test_staged_fixture_reuses_pinned_value_without_calling_create(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            staged = root / 'staged-fixture'
            staged.mkdir()
            (staged / 'arena.dat').write_bytes(b'staged fixture')
            suite = dict(name='first', kind='reaver', target='first', group='exec',
                         entrypoint='check', fixture=['fixture', 'create'])
            copied_from = []
            captured = []
            def copy(source, target):
                copied_from.append(source)
                target.mkdir(parents=True)
            def execute(_command, directory, source, _timeout):
                captured.append(source)
                (directory / 'out.log').write_text(
                    '("TEST" "pass" "first" "~:module" "~:" "~:")\n' + runner.DONE + '\n')
                return 0, True, 0.0
            with patch.object(runner, 'copy_template', copy), \
                 patch.object(runner, 'run_process', execute):
                result = runner.run_group([suite], 'wisp', root, root, 1,
                                          staged_fixture=(('fixture', 'create'), staged))
            self.assertTrue(result['passed'])
            self.assertEqual(copied_from, [staged])
            self.assertNotIn(':create 0', captured[0])
            self.assertIn('(define test_fixture_0 (Unpin test_staged_fixture_val))', captured[0])

    def test_plan_work_items_shards_native_and_slow_reaver_groups(self):
        native = [dict(name=f'foil:t{i}', kind='native', target=f't{i}', group='native',
                       fast=True, timeout=1800, category='foil') for i in range(10)]
        slow = [dict(name=f'pub{i}', kind='reaver', target=f'pub{i}', group='namespace-publication-tests',
                     fast=False, timeout=1800, category='reaver') for i in range(4)]
        fast = [dict(name=f'fast{i}', kind='reaver', target=f'fast{i}', group='test-basic',
                     fast=True, timeout=900, category='reaver') for i in range(3)]
        planned = runner.plan_work_items(native + slow + fast, jobs=4)
        native_shards = [ss for ss in planned if ss[0]['kind'] == 'native']
        self.assertEqual(len(native_shards), 4)
        self.assertEqual(sorted(s['target'] for ss in native_shards for s in ss), [f't{i}' for i in range(10)])
        pub_shards = [ss for ss in planned if ss[0]['group'].startswith('namespace-publication-tests-')]
        self.assertEqual(len(pub_shards), 4)
        basic_groups = [ss for ss in planned if ss[0]['group'] == 'test-basic']
        self.assertEqual(len(basic_groups), 1)
        self.assertEqual(len(basic_groups[0]), 3)
        # jobs=1 preserves unsharded groups
        serial = runner.plan_work_items(native + slow, jobs=1)
        self.assertEqual(len(serial), 2)

    def test_dirty_event_parsing(self):
        import test_artifact_cache as cache
        log = '("TEST-DIRTY" "stdlib/json")\n("TEST-DIRTY" "tests/json")\n("TEST-CACHE" "2" "144")\n'
        dirty = [runner.decode_atom(m.group(1)) for m in cache.DIRTY_EVENT.finditer(log)]
        self.assertEqual(dirty, ['stdlib/json', 'tests/json'])
        self.assertTrue(runner.verdict(log + runner.DONE + '\n', 0)[0])

    def test_lpt_balancing_separates_heavy_native_suites_and_orders_heavy_first(self):
        native = [dict(name=f'foil:tests/{n}', kind='native', target=f'tests/{n}', group='native',
                       fast=True, timeout=1800, category='foil')
                  for n in ('mesa_foot', 'mesa_run', 'a', 'b', 'c', 'd', 'e', 'f')]
        heavy = dict(name='foil-schemagen-tests', kind='reaver', target='foil-schemagen-tests',
                     group='foil-schemagen-tests', fast=True, timeout=900, category='reaver')
        tiny = dict(name='actor-smoke-tests', kind='reaver', target='actor-smoke-tests',
                    group='actor-smoke-tests', fast=True, timeout=900, category='reaver')
        planned = runner.plan_work_items([tiny] + native + [heavy], jobs=4)
        self.assertEqual(planned[0][0]['name'], 'foil-schemagen-tests')
        self.assertEqual(planned[-1][0]['name'], 'actor-smoke-tests')
        shards = [set(s['target'] for s in ss) for ss in planned if ss[0]['kind'] == 'native']
        self.assertFalse(any({'tests/mesa_foot', 'tests/mesa_run'} <= s for s in shards))

    def test_suite_weight_ignores_generic_native_group_timing(self):
        gw = dict(name='foil:tests/gw_mesa', kind='native', target='tests/gw_mesa', group='native')
        self.assertEqual(runner._suite_weight(gw, {'native': 0.2}), 45.0)
        self.assertEqual(runner._suite_weight(gw, {'native': 0.2, 'foil:tests/gw_mesa': 52.0}), 52.0)

    def test_plan_parallel_foil_items_isolates_heavy_and_clusters_families(self):
        with tempfile.TemporaryDirectory() as temporary:
            foil = Path(temporary) / 'foil'
            for rel, body in {
                'vanes.foil': '',
                'stdlib/runtime/grove/a.foil': "-* '/vanes\n",
                'stdlib/runtime/reads/a.foil': "-* '/vanes\n",
                'tests/gw_mesa.foil': "-* '/vanes\n",
                'tests/mesa_foot.foil': "-* '/vanes\n",
                'tests/grove1.foil': "-* '/stdlib/runtime/grove/a\n",
                'tests/grove2.foil': "-* '/stdlib/runtime/grove/a\n",
                'tests/reads1.foil': "-* '/stdlib/runtime/reads/a\n",
                'tests/reads2.foil': "-* '/stdlib/runtime/reads/a\n",
                'tests/core1.foil': "-* '/vanes\n",
                'tests/core2.foil': "-* '/vanes\n",
            }.items():
                p = foil / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text(body)
            selected = [
                dict(name=f'foil:tests/{n}', kind='native', target=f'tests/{n}', group='native',
                     fast=True, timeout=1800, category='foil')
                for n in ('gw_mesa', 'mesa_foot', 'grove1', 'grove2', 'reads1', 'reads2', 'core1', 'core2')
            ]
            planned = runner.plan_parallel_foil_items(selected, jobs=8, source=Path(temporary))
            shards = [set(s['target'] for s in ss) for ss in planned]
            self.assertEqual(set().union(*shards), {s['target'] for s in selected})
            self.assertIn({'tests/gw_mesa'}, shards)
            self.assertIn({'tests/mesa_foot'}, shards)
            self.assertIn({'tests/grove1', 'tests/grove2'}, shards)
            self.assertIn({'tests/reads1', 'tests/reads2'}, shards)

    def test_needs_parallel_build_detects_cold_warm_and_dirty_fanout(self):
        import test_artifact_cache as cache
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            src = root / 'src'
            foil = src / 'foil'
            foil.mkdir(parents=True)
            (foil / 'base.foil').write_text('base-v1\n')
            targets = []
            for i in range(4):
                (foil / f't{i}.foil').write_text("-* '/base\n")
                targets.append(f't{i}')
            hashes = {'base': 'h-base', **{f't{i}': f'h-{i}' for i in range(4)}}
            with patch.object(runner, 'ROOT', root), \
                 patch.object(cache, 'inputs', lambda _s, _t, _w: ('k1', dict(hashes))):
                # Below threshold -> never parallel.
                self.assertFalse(cache.needs_parallel_build('wisp', root, src, targets[:2], threshold=3))
                # Cold (no current.json) -> parallel.
                self.assertTrue(cache.needs_parallel_build('wisp', root, src, targets, threshold=3))
                ns = root / '.check/test-artifacts/k1'
                ns.mkdir(parents=True)
                (ns / 'current.json').write_text(json.dumps({
                    'source_digest': cache._modules_digest(hashes),
                    'module_hashes': dict(hashes),
                    'targets': list(targets),
                }))
                # Exact warm hit -> serial fast path.
                self.assertFalse(cache.needs_parallel_build('wisp', root, src, targets, threshold=3))
                # Fresh flag forces parallel.
                self.assertTrue(cache.needs_parallel_build('wisp', root, src, targets, fresh=True, threshold=3))
                # Single leaf change -> 1 dirty (< 3) -> serial fast path.
                hashes['t0'] = 'h-0-v2'
                self.assertFalse(cache.needs_parallel_build('wisp', root, src, targets, threshold=3))
                # Shared base change -> all 4 targets dirty (>= 3) -> parallel.
                hashes['base'] = 'h-base-v2'
                self.assertTrue(cache.needs_parallel_build('wisp', root, src, targets, threshold=3))

    def test_doctests_count_and_locate_the_frozen_source(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            frozen = root / 'src/foil/example.foil'
            frozen.parent.mkdir(parents=True)
            frozen.write_text("' ?= ((add 1 1) 2)\n")
            live = root / 'checkout/src/foil/example.foil'
            live.parent.mkdir(parents=True)
            live.write_text("+ changed 0\n")
            suite = dict(name='doc:example', kind='docs', target='example',
                         group='doctests')
            def copy(_source, target):
                target.mkdir(parents=True)
            def execute(_command, directory, _input, _timeout):
                (directory / 'out.log').write_text(
                    '("TEST" "pass" "example" "~:1: ?= ((add 1 1) 2)" '
                    '"~:2" "~:2")\n' + runner.DONE + '\n')
                return 0, True, 0.0
            with patch.object(runner, 'ROOT', root / 'checkout'), \
                 patch.object(runner, 'copy_template', copy), \
                 patch.object(runner, 'run_process', execute):
                result = runner.run_group([suite], 'wisp', root, root, 1)
            self.assertTrue(result['passed'])
            self.assertEqual(list(result['locations'].values()),
                             [str(frozen) + ':1'])

    def test_retired_modules_cannot_reenter_module_graph(self):
        retired = {'foil', 'compiler-host', 'helm-host', 'foil-types',
                   'foil-core-types', 'foil-types-tests'}
        sources = list((runner.ROOT / 'src/reaver').glob('*.rvr'))
        modules = {p.stem for p in sources}
        # The closure includes its roots and unresolved dependency names.
        self.assertFalse(retired & runner.reaver_closure(modules))
        suites = runner.inventory()
        self.assertFalse(retired & {s['target'] for s in suites})
        # Old tags are allowed only as deliberately invalid test inputs.
        rejection_tests = {'compiler-inspect-tests'}
        for path in sources:
            if path.stem not in rejection_tests:
                self.assertNotIn('/foil/types/', path.read_text(), str(path))

    def test_type_core_has_no_compiler_or_ffi_dependency(self):
        closure = runner.reaver_closure(['foil-type-core'])
        self.assertFalse({'foil-types', 'foil-core-types', 'foil-builtins',
                          'typed-reaver', 'foil-new-elab', 'foil-new-env'} & closure)

    def test_ffi_producers_do_not_depend_on_elaborator(self):
        closure = runner.reaver_closure(['foil-builtins'])
        self.assertFalse({'foil-types', 'foil-core-types',
                          'foil-new-elab', 'foil-new-env'} & closure)

    def test_compiler_consumers_do_not_import_retired_types(self):
        closure = runner.reaver_closure([
            'foil-new-env', 'foil-lower', 'foil-render',
            'foil-entry', 'compiler-inspect', 'compiler-build',
        ])
        self.assertFalse({'foil-types', 'foil-core-types'} & closure)

    def test_wrapped_fields_and_escaping(self):
        log = '("TEST" "fail" "tests/json"\n "quoted ""case"""\n "a\\\\b" "actual")\n'
        self.assertEqual(runner.events(log), [('fail', 'tests/json', 'quoted "case"', 'a\\b', 'actual')])

    def test_decimal_cords_and_malformed_records(self):
        text = '~:quoted "example"'
        packed = int.from_bytes(text.encode(), 'little')
        log = f'("TEST" "fail" "m" {packed} "~:" "~:")'
        self.assertEqual(runner.events(log)[0][2:], ('quoted "example"', '', ''))
        self.assertFalse(runner.verdict('("TEST" garbage)\n' + runner.DONE, 0)[0])

    def test_completion_is_required_even_on_zero_exit(self):
        self.assertFalse(runner.verdict('', 0)[0])
        self.assertFalse(runner.verdict('(0 ' + runner.DONE + ')', 0)[0])
        self.assertFalse(runner.verdict('("TEST" "start" "m" "case" "~:" "~:")\n' + runner.DONE, 0)[0])
        self.assertTrue(runner.verdict(runner.DONE, 0)[0])
        self.assertFalse(runner.verdict(runner.DONE, -6)[0])
        self.assertFalse(runner.verdict(runner.DONE, 0, False)[0])

    def test_caught_error_trace_is_not_uncaught_error(self):
        self.assertTrue(runner.verdict('("Error" "expected")\n' + runner.DONE, 0)[0])
        self.assertFalse(runner.verdict('("ERROR" "uncaught")\n' + runner.DONE, 0)[0])

    def test_all_nonpass_results_fail(self):
        for status in ['fail', 'error', 'broken', 'unknown']:
            log = f'("TEST" "{status}" "m" "case" "1" "2")\n' + runner.DONE
            self.assertFalse(runner.verdict(log, 0)[0], status)

    def test_large_logs_preserve_protocol_and_failures(self):
        record = '("TEST" "pass" "m"\n  "~:module" "~:" "~:")\n'
        noise = '("compiled-state" ' + 'x' * 100000 + ')\n'
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'out.log'
            for bad in ['', '("TEST" garbage)\n',
                        '("ERROR"\n  ("nested" "failure"))\n',
                        'runtime: arena exhausted\n']:
                log = noise + record + bad + runner.DONE + '\n'
                path.write_text(log)
                compact = runner.report_log(path)
                self.assertLess(len(compact), 2000)
                self.assertEqual(runner.verdict(compact, 0),
                                 runner.verdict(log, 0))
            path.write_text('"FETCH-ORDER-read"\n"FETCH-ORDER-recv"\n')
            self.assertEqual(runner.report_log(path), path.read_text())

    def test_external_template_uses_its_own_publication_lock(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            template = root / 'template-external'
            template.mkdir()
            (root / 'stage.lock').touch()
            (template / 'arena.dat').write_bytes(b'compiler-only-fixture')
            for name in ('arena.writer.lock', 'arena.commit.lock', 'ready', 'planhash'):
                (template / name).touch()
            runner.copy_template(template, root / 'copy')
            self.assertEqual((root / 'copy/arena.dat').read_bytes(), b'compiler-only-fixture')
            self.assertEqual({p.name for p in (root / 'copy').iterdir()}, {'arena.dat'})

    def test_timeout_and_crash(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp)
            code, completed, _ = runner.run_process(
                [sys.executable, '-c', 'import time; time.sleep(10)'], path, '', .05)
            self.assertFalse(completed)
            self.assertNotEqual(code, 0)
            code, completed, _ = runner.run_process(
                [sys.executable, '-c', 'raise SystemExit(9)'], path, '', 5)
            self.assertTrue(completed)
            self.assertEqual(code, 9)

    def test_run_process_retries_native_window_aslr_collision(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp)
            marker = path / 'attempts'
            script = (
                'from pathlib import Path; import sys\n'
                f'm = Path({str(marker)!r})\n'
                'n = int(m.read_text()) if m.exists() else 0\n'
                'm.write_text(str(n + 1))\n'
                'if n < 2:\n'
                '    sys.stderr.write("wisp: cannot open native store ./snap: '
                'native address window 0x7a0000000000 is unavailable; close conflicting mappings or use a fresh process\\n")\n'
                '    raise SystemExit(1)\n'
                'print("RECOVERED")\n'
            )
            code, completed, _ = runner.run_process([sys.executable, '-c', script], path, '', 5)
            self.assertTrue(completed)
            self.assertEqual(code, 0)
            self.assertEqual(int(marker.read_text()), 3)
            self.assertIn('RECOVERED', (path / 'out.log').read_text())

    def test_inventory_has_unique_names(self):
        suites = runner.inventory()
        names = [s['name'] for s in suites]
        self.assertEqual(len(names), len(set(names)))
        self.assertIn('foil:tests/json', names)
        self.assertNotIn('foil:apps/chat/tests', names)
        self.assertNotIn('foil:apps/loom/tests', names)
        self.assertNotIn('foil:apps/nenex/tests', names)
        self.assertIn('doc:stdlib/base', names)
        self.assertIn('foil:tests/helm', names)
        self.assertIn('foil:tests/http_foot', names)
        self.assertFalse(any(name.startswith('helm-') for name in names))

    def test_explicit_demo_preserves_inventory_drift_checks(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            sources = root / 'src/reaver'
            sources.mkdir(parents=True)
            (root / 'test-inventory.json').write_text(json.dumps({
                'groups': [dict(name='demo', modules=['walkthrough-demo'],
                                fast=True, timeout=30, category='reaver')],
                'excluded': {}, 'commands': [],
            }))
            demo = sources / 'walkthrough-demo.rvr'
            demo.touch()
            with patch.object(runner, 'ROOT', root):
                suite, = runner.inventory()
                self.assertEqual(suite['name'], 'walkthrough-demo')
                self.assertTrue(suite['enabled'] and suite['fast'])
                stray = sources / 'forgotten-tests.rvr'
                stray.touch()
                with self.assertRaisesRegex(ValueError, "unclassified=\\['forgotten-tests'\\]"):
                    runner.inventory()
                stray.unlink()
                demo.unlink()
                with self.assertRaisesRegex(ValueError, "missing=\\['walkthrough-demo'\\]"):
                    runner.inventory()

    def test_generated_helpers_are_covered_without_running_as_suites(self):
        suites = {s['name']: s for s in runner.inventory()}
        for helper in ('grove_backend', 'grove_install', 'grove_publication'):
            self.assertNotIn('foil:tests/' + helper, suites)
            self.assertIn('"tests/' + helper + '"',
                          '\n'.join((runner.ROOT / 'src/reaver' / (name + '.rvr')).read_text()
                                    for name in runner.reaver_closure(['foil-grove-tree-tests'])
                                    if (runner.ROOT / 'src/reaver' / (name + '.rvr')).exists()))
        self.assertTrue(suites['foil-grove-tree-tests']['enabled'])
        for name in ('backend', 'action', 'norm', 'role', 'sewn', 'tree'):
            suite = suites['foil-grove-' + name + '-tests']
            self.assertEqual(suite['entrypoint'], 'run' if name == 'backend' else 'check')
            self.assertEqual(suite['fixture'], ['foil-grove-fixture', 'create'])

    def test_missing_command_target_is_rejected(self):
        original = Path.is_file
        target = runner.ROOT / 'extras/mounts/debugger/check-debugger.py'
        with patch.object(Path, 'is_file', lambda path: False if path == target else original(path)):
            with self.assertRaisesRegex(ValueError, 'missing command target: extras/mounts/debugger/check-debugger.py'):
                runner.inventory()

    def test_compiler_inputs_exclude_suites(self):
        files = {p.stem for p in runner.compiler_files()}
        self.assertIn('foil-new-elab', files)
        self.assertIn('foil-new-env', files)
        self.assertNotIn('foil', files)
        self.assertNotIn('schemagen', files)
        self.assertNotIn('foil-test-shrine', files)
        self.assertNotIn('foil-test-cache', files)
        self.assertNotIn('foil-new-elab-tests', files)
        self.assertNotIn('foil-schemagen-tests', files)
        suites = runner.inventory()
        staged = [s['name'] for s in suites if s['enabled']
                  and s['kind'] == 'reaver' and runner.needs_corpus(s['target'])]
        self.assertEqual(staged, [])
        compile_all = next(s for s in suites if s['name'] == 'foil-compile-all-tests')
        self.assertFalse(compile_all['enabled'])

    def test_vendor_census_is_opt_in(self):
        suites = runner.inventory()
        normal = {s['name'] for s in suites if s['enabled']}
        fast = {s['name'] for s in suites if s['enabled'] and s['fast']}
        census = next(s for s in suites if s['name'] == 'foil-schemagen-exhaustive-tests')
        self.assertEqual(census['group'], 'exhaustive')
        self.assertNotIn(census['name'], normal)
        self.assertNotIn(census['name'], fast)
        self.assertIn('foil-schemagen-tests', normal)
        self.assertIn('foil-schemagen-tests', fast)
        self.assertFalse(runner.needs_corpus(census['target']))


@unittest.skipUnless(os.environ.get('WISP') and os.environ.get('TEST_TEMPLATE'),
                     'set WISP and TEST_TEMPLATE for real-runtime probes')
class RuntimeTests(unittest.TestCase):
    def probe(self, root, source):
        code, complete, _ = runner.run_process(
            [os.environ['WISP'], '--file-root', str(root / 'src'),
             'snap', 'root', '_'], root, source + '\n(print "TEST-RUN-DONE")\n', 180)
        log = (root / 'out.log').read_text(errors='replace')
        self.assertTrue(runner.verdict(log, code, complete)[0], log[-6000:])

    def test_shared_fixture_runtime_calls(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            shutil.copytree(runner.ROOT / 'src', root / 'src')
            modules = root / 'src/reaver'
            (modules / 'shared_probe.rvr').write_text(
                '(#bind std (#module std))\n(#import std)\n'
                '(define (create ignored) [17 99])\n(#export create)\n')
            suites = []
            for name, index, expected in [('probe_one', 0, 17), ('probe_two', 1, 99)]:
                (modules / (name + '.rvr')).write_text(
                    '(#bind std (#module std))\n(#import std)\n'
                    f'(define (check fixture) (std:Eq {expected} (std:Ix {index} fixture)))\n'
                    '(#export check)\n')
                suites.append(dict(name=name, target=name, kind='reaver', group='exec',
                                   entrypoint='check', fixture=['shared_probe', 'create']))
            result = runner.run_group(suites, os.environ['WISP'],
                                      Path(os.environ['TEST_TEMPLATE']), root, 180)
            self.assertTrue(result['passed'], (root / 'exec/out.log').read_text()[-6000:])
            # A failed entrypoint must not prevent later shared-fixture suites.
            (modules / 'probe_one.rvr').write_text(
                '(#bind std (#module std))\n(#import std)\n'
                '(define (check fixture) (std:error "fixture probe failure"))\n'
                '(#export check)\n')
            failed_root = root / 'failed'
            failed_root.mkdir()
            (failed_root / 'src').symlink_to(root / 'src')
            result = runner.run_group(suites, os.environ['WISP'],
                                      Path(os.environ['TEST_TEMPLATE']), failed_root, 180)
            self.assertFalse(result['passed'])
            self.assertTrue(any(r[:2] == ('error', 'probe_one') for r in result['records']))
            self.assertTrue(any(r[:2] == ('pass', 'probe_two') for r in result['records']))

    def test_workers_read_preserved_timestamp_edits(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            shutil.copytree(runner.ROOT / 'src', root / 'src')
            dep = root / 'src/foil/cache_probe_dep.foil'
            dep.write_text('+ answer 1\n')
            seed = Path(os.environ['TEST_TEMPLATE'])
            for value in (1, 2):
                stamp = dep.stat()
                dep.write_text(f'+ answer {value}\n')
                os.utime(dep, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
                work = root / str(value)
                work.mkdir()
                (work / 'src').symlink_to(root / 'src')
                runner.copy_template(seed, work / 'snap')
                self.probe(work, '\n'.join([
                    '(#bind source (#module foil-source))',
                    '(#bind fixture (#module foil-test-context))',
                    '(#bind driver (#module foil-new-env))',
                    '(define (check z)',
                    '  (define result (source:compile (fixture:files 0 ["cache_probe_dep"]) 0 "cache_probe_dep"))',
                    f'  assert(Eq {value} (driver:get-perc ["answer"] (_1 result)))',
                    '  1)', 'assert(check 0)']))
                self.assertFalse((work / 'prepare').exists())

    def test_content_changes_invalidate_only_dependent_cache_entries(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            shutil.copytree(runner.ROOT / 'src', root / 'src')
            runner.copy_snapshot(Path(os.environ['TEST_TEMPLATE']), root / 'snap')
            self.probe(root, '''(#bind reef (#module reef))
(#import reef)
(#bind cc (#module foil-test-cache))
(#bind fixture (#module foil-test-context))
(#bind brand (#module shrine-brand))
(#bind driver (#module foil-new-env))
(#bind source (#module foil-source))
(#bind rex (#module rex))
(define (check z)
  (define (read version name)
    (rex:ParseRexNormFile
      (cond
        ((Equal name "dep") (strcat ["+ answer " (showNat version)]))
        ((Equal name "app") "- dep
+ observed answer")
        ((Equal name "other") "+ other 9")
        ((Equal name "generated") "- other
+ generated_value other")
        ((Equal name "alias") "- app")
        (else (error ["missing" name])))))
  (define (compile version cache mod)
    (driver:compile-with (fixture:graph (read version) cache [mod]) (read version) cache mod))
  (define first (compile 1 0 "alias"))
  (define all-cache (_0 (compile 1 (_0 first) "generated")))
  (define (find-entry cache name)
    (find (lambda (perc) (Equal name (driver:perc-name perc))) (driver:cache-results cache)))
  (define (entry cache name) (_0 (find-entry cache name)))
  (define other (entry all-cache "other"))
  assert(Equal ["alias" "app" "dep"] (cc:closure all-cache "alias"))
  assert(Equal ["generated" "other"] (cc:closure all-cache "generated"))
  (define kept (cc:refresh all-cache ["dep"]))
  assert(Eq 2 (Sz (driver:cache-results kept)))
  assert(Equal other (entry kept "other"))
  assert(Equal 0 (find-entry kept "alias"))
  (define rebuilt (compile 2 kept "alias"))
  assert(Eq 2 (driver:get-perc ["observed"] (_1 rebuilt)))
  assert(Equal other (entry (_0 rebuilt) "other"))
  (define importer-edit (cc:refresh (_0 rebuilt) ["app"]))
  assert(Equal (entry (_0 rebuilt) "dep") (entry importer-edit "dep"))
  assert(Equal 0 (find-entry importer-edit "alias"))
  (define generated-edit (cc:refresh all-cache ["other"]))
  assert(Eq 3 (Sz (driver:cache-results generated-edit)))
  assert(Equal 0 (find-entry generated-edit "generated"))
  ;; A failed recompile cannot mutate the retained unrelated modules.
  (define failure (Try (lambda (z)
    (force (driver:compile-with (fixture:graph (read 1) kept ["app"])
      (lambda (name) (error name)) kept "app"))) 0))
  assert(Eq 1 (Hd failure))
  assert(Equal other (entry kept "other"))
  ;; App paths are generated word leaves; their nominal identity survives aliases.
  (define (app-read name) (If (Equal name "app_alias")
      (source:import-tree "apps/probe/main")
      (rex:ParseRexNormFile "+ token\n  : value=nat\n+ value | token 7")))
  (define app-result (driver:compile-with (fixture:graph app-read 0 ["app_alias"]) app-read 0 "app_alias"))
  assert(Equal ["apps/probe/main"] (driver:perc-dependencies (_1 app-result)))
  assert(Equal (brand:encode (Weld (fixture:root "apps/probe/main") [["ts" "token"]]) 1)
    (Hd (driver:get-perc ["value"] (_1 app-result))))
  assert(Equal (driver:get-perc ["value"] (entry (_0 app-result) "apps/probe/main"))
    (driver:get-perc ["value"] (_1 app-result)))
  1)
assert(check 0)
''')

    def test_native_and_doctest_failures_reach_host(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            shutil.copytree(runner.ROOT / 'src', root / 'src')
            (root / 'src/foil/test_probe.foil').write_text(r'''-  stdlib/base
+  identity
  '  ?=  ((identity 1) 1)
  '  ?=  ((identity 1) 2)
  '  ?=  malformed
  \ arg=nat
  ^ nat
  arg
+  mismatches
  \ _=unit
  ^ row[testing/check]
  [(testing/text "bad" "want" "got")
   (testing/nat "later" 1 1)]
+  empty_case
  \ _=unit
  ^ row[testing/check]
  []
+  tests
  ^ row[testing/case]
  [(testing/case "mixed" mismatches)
   (testing/case "empty" empty_case)]
''')
            runner.copy_snapshot(Path(os.environ['TEST_TEMPLATE']), root / 'snap')
            (root / 'src/foil/test_bad.foil').write_text('+ tests missing_test_value\n')
            source = ('(#bind runner (#module foil-test-runner))\n'
                      '(runner:run 0 "native" ["test_bad" "test_probe"])\n'
                      '(runner:run 0 "docs" ["test_probe"])\n'
                      '(print "TEST-RUN-DONE")\n')
            code, complete, _ = runner.run_process(
                [os.environ['WISP'], '--file-root', str(root / 'src'), 'snap', 'root', '_'],
                root, source, 180)
            log = (root / 'out.log').read_text(errors='replace')
            self.assertEqual(code, 0, log[-2000:])
            self.assertTrue(complete)
            good, records = runner.verdict(log, code, complete)
            self.assertFalse(good)
            results = [r for r in records if r[0] != 'start']
            self.assertEqual([r[0] for r in results],
                             ['error', 'fail', 'pass', 'fail', 'pass', 'fail', 'broken'], log[-4000:])
            self.assertEqual(results[1][3:], ('want', 'got'))
            self.assertEqual(results[5][3:], ('2', '1'))


class NamespaceIdentityTests(unittest.TestCase):
    def test_identity_uses_shrine_byte_order(self):
        from namespace_identity import parse_node_identity
        for spelling, number in [("0x01", 1), ("0x11", 17), ("0x0102", 513), ("0x0001", 256)]:
            self.assertEqual((number, spelling), parse_node_identity(spelling))

    def test_identity_rejects_noncanonical_and_zero_spellings(self):
        from namespace_identity import parse_node_identity
        for spelling in ["0x", "0x1", "11", "0xFF", "0x1100", "0x00", "-0x01"]:
            with self.subTest(spelling=spelling), self.assertRaises(ValueError):
                parse_node_identity(spelling)


class ArenaCacheTests(unittest.TestCase):
    def test_foil_closure_and_library_key_ignore_unrelated_foil_files(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            foil = root / 'src/foil'
            (foil / 'sys').mkdir(parents=True)
            (foil / 'stdlib').mkdir(parents=True)
            (foil / 'tests').mkdir(parents=True)
            (foil / 'modules.tsv').write_text('sys/slots\tsys\tsys/slots\n')
            for mod in ('sys/slots', 'sys/types', 'sys/shrine'):
                (foil / f'{mod}.foil').write_text(f'+ {mod.split("/")[-1]} 0\n')
            (foil / 'stdlib/base.foil').write_text("-* '/sys/types\n+ base 1\n")
            (foil / 'stdlib/runtime.foil').write_text("-* '/stdlib/base\n+ rt 2\n")
            (foil / 'tests/unrelated.foil').write_text('+ t 1\n')
            mount_mod = root / 'mount_app.foil'
            mount_mod.write_text("-* '/stdlib/runtime\n+ app 3\n")
            with patch.object(runner, 'ROOT', root):
                closure = [m for m, _ in runner.foil_closure(['stdlib/runtime'])]
                self.assertEqual(closure, ['stdlib/base', 'stdlib/runtime',
                                           'sys/shrine', 'sys/slots', 'sys/types'])
                k1 = runner.library_key('basekey', [])
                (foil / 'tests/unrelated.foil').write_text('+ t 999\n')
                k2 = runner.library_key('basekey', [])
                self.assertEqual(k1, k2)
                (foil / 'stdlib/base.foil').write_text("-* '/sys/types\n+ base 2\n")
                k3 = runner.library_key('basekey', [])
                self.assertNotEqual(k1, k3)
                km1 = runner.library_key('basekey', [('demo', {'demo/app': mount_mod})])
                mount_mod.write_text("-* '/stdlib/runtime\n+ app 4\n")
                km2 = runner.library_key('basekey', [('demo', {'demo/app': mount_mod})])
                self.assertNotEqual(km1, km2)

    def test_copy_snapshot_makes_readonly_source_writable(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            src = root / 'nix-arena'
            src.mkdir()
            arena = src / 'arena.dat'
            arena.write_bytes(b'readonly-arena')
            os.chmod(arena, 0o444)
            dst = root / 'snap'
            runner.copy_snapshot(src, dst)
            copied = dst / 'arena.dat'
            self.assertEqual(copied.read_bytes(), b'readonly-arena')
            self.assertTrue(os.access(copied, os.W_OK))
            os.chmod(arena, 0o644)

    def test_copy_template_handles_readonly_dir_without_stage_lock(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            src = root / 'template-nix-store'
            src.mkdir()
            arena = src / 'arena.dat'
            arena.write_bytes(b'nix-template')
            os.chmod(arena, 0o444)
            dst = root / 'worker-snap'
            runner.copy_template(src, dst)
            self.assertEqual((dst / 'arena.dat').read_bytes(), b'nix-template')
            self.assertTrue(os.access(dst / 'arena.dat', os.W_OK))
            os.chmod(arena, 0o644)

    def test_nix_arena_validation_checks_wisp_path_and_warmup(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            wisp = root / 'wisp'
            wisp.write_bytes(b'fake-wisp')
            other_wisp = root / 'other-wisp'
            other_wisp.write_bytes(b'other-wisp')
            arena = root / 'arena-out'
            arena.mkdir()
            (arena / 'arena.dat').write_bytes(b'prebuilt')
            (arena / 'wisp-path').write_text(str(wisp) + '\n')
            (arena / 'warmup').write_text('1000\n')
            with patch.dict(os.environ, {'SHRINE_CORE_LIBRARY_ARENA': str(arena),
                                         'SHRINE_NIX_CACHE': '1'}, clear=False):
                self.assertEqual(runner.nix_arena('core-library-arena', str(wisp), 5, '1000'), arena)
                self.assertIsNone(runner.nix_arena('core-library-arena', str(other_wisp), 5, '1000'))
                self.assertIsNone(runner.nix_arena('core-library-arena', str(wisp), 5, '500'))
            with patch.dict(os.environ, {'SHRINE_CORE_LIBRARY_ARENA': str(arena),
                                         'SHRINE_NIX_CACHE': '0'}, clear=False):
                self.assertIsNone(runner.nix_arena('core-library-arena', str(wisp), 5, '1000'))

    def test_stage_library_adopts_nix_core_library_without_invoking_wisp(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / 'src/plan').mkdir(parents=True)
            (root / 'src/reaver').mkdir(parents=True)
            (root / 'src/foil/sys').mkdir(parents=True)
            (root / 'src/foil/stdlib').mkdir(parents=True)
            (root / 'x').mkdir(parents=True)
            (root / 'x/stage-lib').write_text('# stub\n')
            (root / 'src/plan/boot.plan').write_text('0\n')
            for mod in ('std', 'quip', 'rex', 'foil-new-env', 'plangrm', 'eden', 'foil-bootstrap'):
                (root / f'src/reaver/{mod}.rvr').write_text('0\n')
            (root / 'src/foil/modules.tsv').write_text('sys/slots\tsys\tsys/slots\n')
            for mod in ('sys/slots', 'sys/types', 'sys/shrine', 'stdlib/runtime'):
                (root / f'src/foil/{mod}.foil').write_text('+ x 0\n')
            wisp = root / 'wisp'
            wisp.write_bytes(b'fake-wisp')
            arena = root / 'nix-core-lib'
            arena.mkdir()
            (arena / 'arena.dat').write_bytes(b'prebuilt-core-lib')
            os.chmod(arena / 'arena.dat', 0o444)
            (arena / 'wisp-path').write_text(str(wisp) + '\n')
            (arena / 'warmup').write_text('1000\n')
            def fail_run(*_a, **_kw):
                raise AssertionError('wisp should not run when Nix core-library-arena hits')
            with patch.object(runner, 'ROOT', root), \
                 patch.object(runner, 'run_process', fail_run), \
                 patch.dict(os.environ, {'SHRINE_CORE_LIBRARY_ARENA': str(arena),
                                         'SHRINE_NIX_CACHE': '1'}, clear=False):
                tpl = runner.stage_library(str(wisp), None, [], 30, '1000')
                self.assertEqual((tpl / 'arena.dat').read_bytes(), b'prebuilt-core-lib')
                self.assertTrue(os.access(tpl / 'arena.dat', os.W_OK))
                self.assertTrue((tpl / 'ready').is_file())
            os.chmod(arena / 'arena.dat', 0o644)

    def test_nix_arena_closures_match_python(self):
        import subprocess
        nix = shutil.which('nix')
        if not nix:
            self.skipTest('nix not available')
        proc = subprocess.run(
            [nix, '--extra-experimental-features', 'nix-command flakes',
             'eval', '--no-update-lock-file', '--json', f'path:{runner.ROOT}#arenaClosures'],
            capture_output=True, text=True, timeout=30)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        closures = json.loads(proc.stdout)
        self.assertEqual(closures['boot'], sorted(runner.reaver_closure(['std', 'quip', 'rex'])))
        self.assertEqual(closures['compiler'], sorted(runner.reaver_closure(['foil-new-env', 'std', 'quip'])))
        self.assertEqual(closures['eden-modules'], sorted(runner.reaver_closure(runner.EDEN_STAGE_MODULES)))
        self.assertEqual(closures['core-library'],
                         [m for m, _ in runner.foil_closure(runner.LIBRARY_KERNEL)])

    def test_mount_layer_key_and_incremental_seeding(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            foil = root / 'src/foil'
            (foil / 'sys').mkdir(parents=True)
            (foil / 'stdlib').mkdir(parents=True)
            (foil / 'tests').mkdir(parents=True)
            (foil / 'modules.tsv').write_text('sys/slots\tsys\tsys/slots\n')
            for mod in ('sys/slots', 'sys/types', 'sys/shrine'):
                (foil / f'{mod}.foil').write_text(f'+ {mod.split("/")[-1]} 0\n')
            (foil / 'stdlib/runtime.foil').write_text("-* '/sys/types\n+ rt 1\n")
            (foil / 'tests/unrelated.foil').write_text('+ u 1\n')
            m1 = root / 'app1.foil'
            m2 = root / 'app2.foil'
            m1.write_text("-* '/stdlib/runtime\n+ a 1\n")
            m2.write_text("-* '/stdlib/runtime\n- app1\n+ b 2\n")
            base = root / '.check/template-library-core1'
            base.mkdir(parents=True)
            (base / 'arena.dat').write_bytes(b'core-arena')
            (base / 'ready').write_text('core1')
            calls = []
            def fake_run(_cmd, directory, source, _timeout, _env=None):
                calls.append(((directory / 'snap/arena.dat').read_bytes(), source))
                (directory / 'snap/arena.dat').write_bytes(f'layer-{len(calls)}'.encode())
                (directory / 'out.log').write_text(
                    '("MOUNT-LAYER-STAGED" 1 1)\n' + runner.DONE + '\n')
                return 0, True, 0.1
            with patch.object(runner, 'ROOT', root), \
                 patch.object(runner, 'run_process', fake_run):
                # Empty mount modules returns base directly without running wisp.
                self.assertEqual(runner.stage_mount_layer('wisp', base, 17, [('empty', {})], 30), base)
                self.assertEqual(len(calls), 0)
                # Key ignores unrelated test files, responds to mount edit or node change.
                k1 = runner.mount_layer_key('core1', 17, [('m1', {'app1': m1})])
                (foil / 'tests/unrelated.foil').write_text('+ u 2\n')
                self.assertEqual(k1, runner.mount_layer_key('core1', 17, [('m1', {'app1': m1})]))
                self.assertNotEqual(k1, runner.mount_layer_key('core1', 18, [('m1', {'app1': m1})]))
                # First mount build starts from base with prior=[].
                t1 = runner.stage_mount_layer('wisp', base, 17, [('m1', {'app1': m1})], 30)
                self.assertEqual(calls[0][0], b'core-arena')
                self.assertIn('_mount_resolve [] ["app1"]', calls[0][1])
                self.assertTrue((t1 / 'has-staged-mounts').is_file())
                # Identical call hits cache immediately.
                self.assertEqual(runner.stage_mount_layer('wisp', base, 17, [('m1', {'app1': m1})], 30), t1)
                self.assertEqual(len(calls), 1)
                # Adding a second mount seeds from t1 with prior=staged_mounts!
                t2 = runner.stage_mount_layer('wisp', base, 17, [('m1', {'app1': m1}), ('m2', {'app2': m2})], 30)
                self.assertEqual(calls[1][0], b'layer-1')
                self.assertIn('_mount_resolve staged_mounts ["app1" "app2"]', calls[1][1])
                # Different node number starts fresh from base with prior=[].
                runner.stage_mount_layer('wisp', base, 18, [('m1', {'app1': m1})], 30)
                self.assertEqual(calls[2][0], b'core-arena')
                self.assertIn('_mount_resolve [] ["app1"]', calls[2][1])


if __name__ == '__main__':
    unittest.main()

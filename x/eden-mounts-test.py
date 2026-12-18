"""Mount selection and launcher contracts, without Nix or a runtime."""
import json
import os
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from contextlib import ExitStack
from eden_mounts import catalog, select, runtime_specs, ScanBridge, prepare, runtime_literal
from eden_world import begin_world, read_world, write_world, CHECKPOINT, STATUS
from eden_runtime import (
    startup_ready, startup_failed, terminal_exit_status,
    read_status, status_ready, status_failed,
)


class MountTests(unittest.TestCase):
    def test_ready_waits_for_activation_and_reports_failure(self):
        listening = '"HTTP foot listening"\n'
        self.assertFalse(startup_ready(listening, 'DONE'))
        success = '("DONE" (0 17))\n'
        self.assertFalse(startup_ready(success, 'DONE'))
        self.assertTrue(startup_ready(listening + success, 'DONE'))
        self.assertTrue(startup_ready(listening + '("EDEN-WORLD-READY" "committed")\n', 'DONE'))
        self.assertTrue(startup_ready(listening + '(0 "EDEN-WORLD-READY"\n "committed")\n', 'DONE'))
        failure = listening + '("DONE" (1 "activation failed"))\n'
        self.assertFalse(startup_ready(failure, 'DONE'))
        self.assertTrue(startup_failed(failure, 'DONE'))

    def test_status_file_readiness_requires_http_listening(self):
        status_path = self.root / STATUS
        self.assertIsNone(read_status(status_path))
        status_path.write_text('not-json\n')
        self.assertIsNone(read_status(status_path))
        status_path.write_text('{"event":"ready","attempt":"tok-1","port":8130}\n')
        st = read_status(status_path)
        self.assertTrue(status_ready(st, ('ready',)))
        self.assertFalse(status_failed(st))
        # Status alone must not claim ready before HTTP foot logs listening.
        self.assertFalse(startup_ready('', 'DONE', st))
        self.assertTrue(startup_ready('"HTTP foot listening"\n', 'DONE', st))
        status_path.write_text('{"event":"error","message":"boom"}\n')
        err = read_status(status_path)
        self.assertTrue(status_failed(err))
        self.assertTrue(startup_failed('', 'DONE', err))
        # Checkpoint recovery accepts structured status event with matching attempt.
        world = self.root / 'world'
        (world / 'src').mkdir(parents=True)
        attempt = begin_world(world, ['demo'], 8130, '0x11', [])
        (world / 'src' / STATUS).write_text(json.dumps({'event': 'ready', 'attempt': attempt}) + '\n')
        desc = read_world(world)
        self.assertEqual(desc['state'], 'ready')

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def bag(self, name, **options):
        folder = self.root / 'mounts' / name
        folder.mkdir(parents=True)
        data = dict(version=1, name=name, modules={}, dependencies=[])
        data.update(options)
        (folder / 'mount.json').write_text(json.dumps(data))
        return folder

    def test_initializing_world_keeps_configuration_without_claiming_a_checkpoint(self):
        attempt = begin_world(self.root, ['probe'], 8450, '0x11', [])
        saved = read_world(self.root)
        self.assertEqual(saved['state'], 'initializing')
        self.assertEqual(saved['mounts'], ['probe'])
        self.assertEqual(saved['port'], 8450)
        self.assertNotEqual(begin_world(self.root, ['probe'], 8450, '0x11', []), attempt)

    def test_checkpoint_receipt_recovers_after_launcher_interruption(self):
        attempt = begin_world(self.root, ['probe'], 8450, '0x11', [])
        (self.root / 'src').mkdir()
        receipt = self.root / 'src' / CHECKPOINT
        receipt.write_text(attempt[:-1])
        self.assertEqual(read_world(self.root)['state'], 'initializing')
        receipt.write_text(attempt)
        self.assertEqual(read_world(self.root)['state'], 'ready')
        self.assertNotIn('attempt', json.loads((self.root / 'world.json').read_text()))
        receipt.unlink()
        self.assertEqual(read_world(self.root)['state'], 'ready')

    def test_receipt_from_an_old_attempt_cannot_complete_a_new_boot(self):
        attempt = begin_world(self.root, [], 8450, '0x11', [])
        (self.root / 'src').mkdir()
        (self.root / 'src' / CHECKPOINT).write_text(attempt)
        begin_world(self.root, [], 8450, '0x11', [])
        self.assertEqual(read_world(self.root)['state'], 'initializing')

    def test_legacy_descriptors_remain_resumable_and_invalid_state_is_rejected(self):
        write_world(self.root, dict(mounts=[], port=8450, node='0x11'))
        self.assertEqual(read_world(self.root)['state'], 'ready')
        write_world(self.root, dict(mounts=[], port=8450, node='0x11', state='unknown'))
        with self.assertRaisesRegex(ValueError, 'invalid lifecycle state'):
            read_world(self.root)

    def test_resume_prepares_hosts_without_requiring_source_files(self):
        self.bag('saved', modules={'saved': 'missing.foil'})
        mounts = select(self.root, ['saved'])
        with ExitStack() as cleanup:
            with self.assertRaisesRegex(ValueError, 'missing module source'):
                prepare(mounts, self.root, False, cleanup, {})
            prepared = prepare(mounts, self.root, False, cleanup, {}, require_sources=False)
        self.assertEqual(prepared[0][0].name, 'saved')

    def test_dependency_order_and_deduplication(self):
        self.bag('shared')
        self.bag('left', dependencies=['shared'])
        self.bag('right', dependencies=['shared'])
        self.assertEqual([m.name for m in select(self.root, ['right', 'left', 'right'])],
                         ['shared', 'right', 'left'])
        self.assertEqual(select(self.root, []), [])

    def test_declarative_hands_validation_and_conflict_detection(self):
        self.bag('good', hands=[{
            'path': ['io', 'worker'],
            'form': ['lib', 'good', 'worker_hand'],
            'crew': {'src': ['z', ['io', 'mesa']]},
            'seed': {'domain': 'urbtc', 'limit': 16, 'active': True},
        }])
        mounts = select(self.root, ['good'])
        self.assertEqual(len(mounts), 1)
        self.bag('dup', hands=[{
            'path': ['io', 'worker'],
            'form': ['lib', 'dup', 'other_hand'],
        }])
        with self.assertRaisesRegex(ValueError, 'Duplicate hand path'):
            select(self.root, ['good', 'dup'])
        self.bag('badcare', hands=[{
            'path': ['io', 'bad'],
            'form': ['lib', 'badcare', 'h'],
            'crew': {'src': ['w', ['io', 'mesa']]},
        }])
        with self.assertRaisesRegex(ValueError, 'invalid hand crew entry'):
            catalog(self.root)

    @unittest.skipUnless(os.environ.get('WISP'), 'Native descriptor check requires WISP')
    def test_descriptor_bytes_and_named_fields(self):
        import test_runner as runner
        bag = self.bag('example', modules={'example': 'main.foil'}, pinned_modules=['example'],
                       http={'module': 'example', 'entry': ['example', 'http']},
                       description='quotes " and slash \\ and café' * 400)
        source = self.root / 'src'
        shutil.copytree(runner.ROOT / 'src', source)
        specs = runtime_specs([(select(self.root, ['example'])[0], bag, ['session token'], None)], source)
        self.assertEqual(specs[0][15], ['example'])
        (source / 'expected.json').write_text(specs[0][2])
        work = self.root / 'worker'
        template = Path(os.environ['TEST_TEMPLATE']) if os.environ.get('TEST_TEMPLATE') else runner.stage(os.environ['WISP'], False, 60)
        runner.copy_template(template, work / 'snap')
        script = '\n'.join([
            '(#bind std (#module std))', '(#import std)',
            '(#bind reef (#module reef))',
            '(#bind newtype (#module newtype))', '(#import newtype)',
            '(#bind eden (#module eden))',
            '(define MountSpec eden:MountSpec)',
            '(define MountHook eden:MountHook)',
            '(define spec (_0 ' + runtime_literal(specs) + '))',
            '(define stripped (MountSpec.=host-arguments [] spec))',
            '(define good (And (Eq (Sz spec) 16)',
            '  (And (Eq (MountSpec.manifest spec) (reef:read-text-file "expected.json"))',
            '  (And (Equal (MountSpec.name spec) "example")',
            '  (And (Equal (MountHook.module (MountSpec.http spec)) "example")',
            '  (And (Equal (MountHook.entry (MountSpec.http spec)) ["example" "http"])',
            '  (And (Equal (MountSpec.terminal spec) 0)',
            '  (And (Equal (MountSpec.pinned-modules spec) ["example"])',
            '  (And (Equal (MountSpec.host-arguments stripped) [])',
            '       (Equal (MountSpec.=host-arguments ["session token"] stripped) spec))))))))))',
            '(print (If good "MOUNT-ENCODING-PASS" "MOUNT-ENCODING-FAIL"))',
            '(print "TEST-RUN-DONE")', ''])
        code, complete, _ = runner.run_process([os.environ['WISP'], '--file-root', str(source), 'snap', 'root', '_'], work, script, 60)
        log = (work / 'out.log').read_text()
        self.assertEqual(code, 0, log)
        self.assertTrue(complete, log)
        self.assertIn('"MOUNT-ENCODING-PASS"', log)
        self.assertNotIn('"MOUNT-ENCODING-FAIL"', log)

    @unittest.skipUnless(os.environ.get('WISP'), 'Native handoff check requires WISP')
    def test_run_handoff_preserves_the_programs_saved_root(self):
        import test_runner as runner
        runtime = os.environ['WISP']
        template = runner.stage(runtime, False, 120)
        worker = self.root / 'handoff'
        runner.copy_template(template, worker / 'snap')
        script = '\n'.join([
            '(#bind std (#module std))', '(#import std)',
            '(#run (begin (Save (Pin (lambda (args) (print "SAVED-ROOT-RAN")))) (print "HANDOFF-DONE")))',
            '(print "REPL-MUST-NOT-RESUME")', ''])
        command = [runtime, '--file-root', str(runner.ROOT / 'src'), 'snap', 'root', '_']
        code, complete, _ = runner.run_process(command, worker, script, 60)
        log = (worker / 'out.log').read_text()
        self.assertEqual(code, 0, log)
        self.assertTrue(complete, log)
        self.assertIn('"HANDOFF-DONE"', log)
        self.assertNotIn('"REPL-MUST-NOT-RESUME"', log)
        code, complete, _ = runner.run_process(command, worker, '', 60)
        log = (worker / 'out.log').read_text()
        self.assertEqual(code, 0, log)
        self.assertTrue(complete, log)
        self.assertIn('"SAVED-ROOT-RAN"', log)

    def test_runtime_grove_default_prelude_resolves(self):
        bag = self.bag('example', grove=[dict(root=['gov', 'example'], files=['main.grove'])])
        source = self.root / 'src'
        source.mkdir()
        specs = runtime_specs([(select(self.root, ['example'])[0], bag, [], None)], source)
        prelude = specs[0][4][0][2]
        self.assertTrue((Path(__file__).resolve().parent.parent / 'src/foil' /
                         (prelude + '.foil')).is_file(), prelude)

    def test_unknown_and_cycles(self):
        self.bag('a', dependencies=['b'])
        self.bag('b', dependencies=['a'])
        with self.assertRaisesRegex(ValueError, 'Unknown'):
            select(self.root, ['missing'])
        with self.assertRaisesRegex(ValueError, 'Cyclic'):
            select(self.root, ['a'])

    def test_conflicting_ownership_and_routes(self):
        self.bag('a', modules={'common': 'a.foil'})
        self.bag('b', modules={'common': 'b.foil'})
        with self.assertRaisesRegex(ValueError, 'owned by both'):
            select(self.root, ['a', 'b'])
        self.bag('c', grove=[dict(root=['gov','example'], files=['one.grove'])])
        self.bag('d', grove=[dict(root=['gov','example','child'], files=['two.grove'])])
        with self.assertRaisesRegex(ValueError, 'Conflicting publication'):
            select(self.root, ['c','d'])
        self.bag('e', routes=['/ns'])
        self.bag('f', routes=['/ns'])
        with self.assertRaisesRegex(ValueError, 'Duplicate HTTP'):
            select(self.root, ['e','f'])

    def test_flat_file_validation(self):
        self.bag('bad', modules={'main': '../main.foil'})
        with self.assertRaisesRegex(ValueError, 'must be flat'):
            catalog(self.root)

    def test_live_scan_and_logical_module_names(self):
        bag = self.bag('app', modules={'apps/app/main': 'main.foil'})
        source = bag / 'main.foil'
        source.write_text('+ value 1\n')
        mount = select(self.root, ['app'])[0]
        root = self.root / 'runtime'
        root.mkdir()
        specs = runtime_specs([(mount, bag, [], None)], root)
        self.assertEqual(specs[0][3], [('apps/app/main', 'main.foil')])
        self.assertFalse((root/'foil').exists())
        scanner = ScanBridge.__new__(ScanBridge)
        scanner.roots = {'mounts/app': bag}
        scanner.destination = root
        scanner.refresh('mounts/app')
        source.write_text('+ value 2\n')
        scanner.refresh('mounts/app')
        self.assertEqual((root/'mounts/app/main.foil').read_text(), '+ value 2\n')
        source.unlink()
        scanner.refresh('mounts/app')
        self.assertFalse((root/'mounts/app/main.foil').exists())
        (bag/'mount.json').unlink()
        with self.assertRaisesRegex(ValueError, 'Missing mount descriptor'):
            scanner.refresh('mounts/app')
        self.assertTrue((root/'mounts/app/mount.json').exists())

    def test_dependency_hooks_are_explicit_and_survive_runtime_encoding(self):
        self.bag('provider', modules={'shared_hooks': 'hooks.foil'})
        self.bag('middle', dependencies=['provider'])
        hooks = {key: dict(module='shared_hooks', entry=['hooks', key])
                 for key in ('publish', 'install', 'http')}
        self.bag('consumer', dependencies=['middle'], routes=['/consumer'], **hooks)
        selected = select(self.root, ['consumer'])
        source = self.root / 'runtime'; source.mkdir()
        specs = runtime_specs([(m, m.root, [], None) for m in selected], source)
        self.assertEqual(specs[-1][12], ['shared_hooks', ['hooks', 'publish']])
        self.assertEqual(specs[-1][14], ['shared_hooks', ['hooks', 'install']])
        self.assertEqual(specs[-1][6], ['shared_hooks', ['hooks', 'http']])
        self.assertEqual(specs[-1][11], ['/consumer'])
        self.assertEqual(specs[0][12], [])

    def test_hook_provider_must_be_a_dependency(self):
        self.bag('provider', modules={'shared_hooks': 'hooks.foil'})
        self.bag('consumer', publish=dict(module='shared_hooks', entry=['publish']))
        with self.assertRaisesRegex(ValueError, 'entrypoint.*dependency'):
            select(self.root, ['provider', 'consumer'])

    def test_selected_host_validates_its_descriptor(self):
        bag = self.bag('consumer', host='host.py', options={'allowed': False})
        (bag / 'host.py').write_text("def validate(data):\n"
                                    "    if not data['options']['allowed']:\n"
                                    "        raise ValueError('invalid consumer options')\n")
        with self.assertRaisesRegex(ValueError, 'invalid consumer options'):
            select(self.root, ['consumer'])
        self.assertEqual(select(self.root, []), [])

    def test_host_cleanup_after_startup_preparation_failure(self):
        first = self.bag('first', host='host.py')
        (first / 'host.py').write_text("def prepare(root, work, check, cleanup, context):\n"
            "    marker = root / 'companion-alive'\n"
            "    marker.write_text('started')\n"
            "    cleanup.callback(marker.unlink)\n"
            "    return root, []\n")
        self.bag('broken', dependencies=['first'], modules={'absent': 'missing.foil'})
        with self.assertRaisesRegex(ValueError, 'missing module source'):
            with ExitStack() as cleanup:
                prepare(select(self.root, ['broken']), self.root / 'work', True, cleanup, {})
        self.assertFalse((first / 'companion-alive').exists())

    def test_core_modules_cannot_be_overridden(self):
        self.bag('shadow', modules={'stdlib/runtime': 'eden.foil'})
        with self.assertRaisesRegex(ValueError, 'belongs to core'):
            select(self.root, ['shadow'])

    def test_terminal_registration_and_preflight(self):
        from mount_tools import create
        folder = create(self.root, 'terminal-demo', terminal=True)
        mount = select(self.root, ['terminal-demo'])[0]
        self.assertTrue((folder / 'cli.foil').exists())
        source = self.root / 'src'; source.mkdir()
        spec = runtime_specs([(mount, folder, [], None)], source)[0]
        self.assertEqual(spec[13], ['apps/terminal_demo/cli', ['terminal', 'main']])
        launcher = Path(__file__).with_name('eden')
        for flags, error in ((['--terminal', 'terminal-demo', '--check'], 'cannot be combined'),
                             (['--world', str(self.root / 'world'), '--terminal', 'terminal-demo'], 'currently supports HTTP'),
                             (['--world', str(self.root / 'world'), '--wire-port', '8679'], 'currently supports HTTP'),
                             (['--', 'unexpected'], 'require --terminal')):
            result = subprocess.run([sys.executable, str(launcher), '--extras-root', str(self.root), *flags],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 2)
            self.assertIn(error, result.stderr)
        data = json.loads((folder / 'mount.json').read_text())
        data.pop('terminal')
        (folder / 'mount.json').write_text(json.dumps(data))
        result = subprocess.run([sys.executable, str(launcher), '--extras-root', str(self.root),
                                 '--terminal', 'terminal-demo'], capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn('no terminal entrypoint', result.stderr)
        data['terminal'] = {'module': 'absent', 'entry': ['main']}
        (folder / 'mount.json').write_text(json.dumps(data))
        with self.assertRaisesRegex(ValueError, 'terminal entrypoint'):
            catalog(self.root)

    def test_terminal_results(self):
        from contextlib import redirect_stderr
        from io import StringIO
        result = self.root / 'result.json'
        for code in (0, 7, 255):
            result.write_text(json.dumps({'ok': True, 'status': code}))
            self.assertEqual(terminal_exit_status(0, result, 'log'), code)
        result.write_text(json.dumps({'ok': False, 'error': 'boom'}))
        with redirect_stderr(StringIO()) as errors:
            self.assertEqual(terminal_exit_status(0, result, 'log'), 1)
        self.assertIn('boom', errors.getvalue())

    def test_help_lists_generic_flags_only(self):
        launcher = Path(__file__).with_name('eden')
        result = subprocess.run([sys.executable, str(launcher), '--help'], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0)
        for flag in ('--mount', '--extras-root', '--list-mounts', '--wire-port', '--terminal'):
            self.assertIn(flag, result.stdout)
        for flag in ('--debug', '--srs', '--codex', '--mash-root'):
            self.assertNotIn(flag, result.stdout)
        result = subprocess.run([sys.executable, str(launcher), '--srs'], capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)


if __name__ == '__main__':
    unittest.main()

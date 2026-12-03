"""Mount selection and launcher contracts, without Nix or a runtime."""
import importlib.machinery
import importlib.util
import json
import os
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from contextlib import ExitStack
from eden_mounts import catalog, select, host_arguments, file_mounts, prepare
from eden_world import begin_world, read_world, write_world, keep_mounts, CHECKPOINT, LAUNCH
from eden_runtime import startup_ready, startup_failed, terminal_exit_status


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
        receipt = self.root / CHECKPOINT
        receipt.parent.mkdir(parents=True)
        receipt.write_text(attempt[:-1])
        self.assertEqual(read_world(self.root)['state'], 'initializing')
        receipt.write_text(attempt)
        self.assertEqual(read_world(self.root)['state'], 'ready')
        self.assertNotIn('attempt', json.loads((self.root / 'world.json').read_text()))
        receipt.unlink()
        self.assertEqual(read_world(self.root)['state'], 'ready')

    def test_receipt_from_an_old_attempt_cannot_complete_a_new_boot(self):
        attempt = begin_world(self.root, [], 8450, '0x11', [])
        (self.root / CHECKPOINT).parent.mkdir(parents=True)
        (self.root / CHECKPOINT).write_text(attempt)
        begin_world(self.root, [], 8450, '0x11', [])
        self.assertEqual(read_world(self.root)['state'], 'initializing')

    def test_legacy_descriptors_remain_resumable_and_invalid_state_is_rejected(self):
        write_world(self.root, dict(mounts=[], port=8450, node='0x11'))
        self.assertEqual(read_world(self.root)['state'], 'ready')
        self.assertEqual(read_world(self.root)['launch'], 1)
        write_world(self.root, dict(mounts=[], port=8450, node='0x11', state='unknown'))
        with self.assertRaisesRegex(ValueError, 'invalid lifecycle state'):
            read_world(self.root)

    def test_a_new_world_takes_mounts_at_a_later_start(self):
        begin_world(self.root, ['probe'], 8450, '0x11', [])
        self.assertEqual(read_world(self.root)['launch'], LAUNCH)
        keep_mounts(self.root, ['probe', 'chat'])
        self.assertEqual(read_world(self.root)['mounts'], ['probe', 'chat'])

    def test_the_launcher_hands_over_names_and_the_file_table(self):
        bag = self.bag('app', modules={'apps/app/main': 'main.foil'})
        mount = select(self.root, ['app'])[0]
        self.assertEqual(host_arguments([(mount, bag, ['session token'], None)]), [['app', ['session token']]])
        source = self.root / 'src'
        (source / 'foil').mkdir(parents=True)
        (source / 'reaver').mkdir()
        (source / 'note.txt').write_text('not a folder')
        table = file_mounts(source, self.root, self.root / 'io')
        self.assertEqual(table[0::2], ['--file-mount'] * 4)
        self.assertEqual(table[1::2], [f'/foil={source / "foil"}', f'/reaver={source / "reaver"}',
                                      f'/mounts={self.root / "mounts"}', f'/io={self.root / "io"}'])

    def test_a_host_hook_leaves_the_mount_in_its_own_folder(self):
        bag = self.bag('built', host='host.py')
        (bag / 'host.py').write_text("def prepare(root, work, check, cleanup, context):\n"
                                    "    return work, []\n")
        with self.assertRaisesRegex(ValueError, 'its own folder'):
            with ExitStack() as cleanup:
                prepare(select(self.root, ['built']), self.root / 'work', True, cleanup, {})

    def test_dependency_order_and_deduplication(self):
        self.bag('shared')
        self.bag('left', dependencies=['shared'])
        self.bag('right', dependencies=['shared'])
        self.assertEqual([m.name for m in select(self.root, ['right', 'left', 'right'])],
                         ['shared', 'right', 'left'])
        self.assertEqual(select(self.root, []), [])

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

    def test_unknown_and_cycles(self):
        self.bag('a', dependencies=['b'])
        self.bag('b', dependencies=['a'])
        with self.assertRaisesRegex(ValueError, 'Unknown'):
            select(self.root, ['missing'])
        with self.assertRaisesRegex(ValueError, 'Cyclic'):
            select(self.root, ['a'])

    def test_flat_file_validation(self):
        self.bag('bad', modules={'main': '../main.foil'})
        with self.assertRaisesRegex(ValueError, 'must be flat'):
            catalog(self.root)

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
        broken = self.bag('broken', dependencies=['first'], host='host.py')
        (broken / 'host.py').write_text("def prepare(root, work, check, cleanup, context):\n"
                                       "    return work, []\n")
        with self.assertRaisesRegex(ValueError, 'its own folder'):
            with ExitStack() as cleanup:
                prepare(select(self.root, ['broken']), self.root / 'work', True, cleanup, {})
        self.assertFalse((first / 'companion-alive').exists())

    def test_terminal_registration_and_preflight(self):
        from mount_tools import create
        folder = create(self.root, 'terminal-demo', terminal=True)
        mount = select(self.root, ['terminal-demo'])[0]
        self.assertTrue((folder / 'cli.foil').exists())
        self.assertEqual(mount.manifest['terminal'], {'module': 'apps/terminal_demo/cli', 'entry': ['terminal', 'main']})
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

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
from eden_mounts import select, file_mounts, held_world
from eden_host import prepare, without_own
from eden_runtime import runtime_failed, terminal_exit_status


class MountTests(unittest.TestCase):
    def test_the_log_is_read_only_for_what_the_world_cannot_say(self):
        self.assertFalse(runtime_failed('"HTTP foot listening"\n(0 "Activating mount" "probe")\n'))
        self.assertTrue(runtime_failed('prefix\n("ERROR"\n "failed")'))
        self.assertTrue(runtime_failed('pump: listen failed'))
        self.assertFalse(runtime_failed('(0 "print" (0 "ERROR" 0))'))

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

    def test_a_saved_world_says_what_it_is(self):
        self.assertIsNone(held_world(None))
        self.assertIsNone(held_world(self.root))
        said = self.root / 'io/eden/world'
        said.parent.mkdir(parents=True)
        said.write_text('{"node":"/0x11","port":8450,"mounts":["probe","mcp"]}')
        self.assertEqual(held_world(self.root), dict(node='0x11', port=8450, mounts=['probe', 'mcp']))
        said.write_text('{"node":"/0x11"')
        with self.assertRaisesRegex(ValueError, 'not what a world writes'):
            held_world(self.root)

    def test_the_launcher_hands_over_names_and_the_file_table(self):
        bag = self.bag('app', modules={'apps/app/main': 'main.foil'})
        mount = select(self.root, ['app'])[0]
        self.assertEqual(mount.root, bag.resolve())
        # x/eden-host keeps its own arguments and gives x/eden the rest.
        self.assertEqual(without_own(['--mount', 'app', '--check', '--wire-port', '8679', '--request-timeout=5',
                                      '--port', '8130']), ['--mount', 'app', '--port', '8130'])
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

    def test_selected_host_validates_its_descriptor(self):
        bag = self.bag('consumer', host='host.py', options={'allowed': False})
        (bag / 'host.py').write_text("def validate(data):\n"
                                    "    if not data['options']['allowed']:\n"
                                    "        raise ValueError('invalid consumer options')\n")
        with self.assertRaisesRegex(ValueError, 'invalid consumer options'):
            with ExitStack() as cleanup:
                prepare(select(self.root, ['consumer']), self.root / 'work', True, cleanup, {})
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
        host = Path(__file__).with_name('eden-host')
        for tool, flags, error in ((host, ['--terminal', 'terminal-demo', '--check'], 'cannot be combined'),
                                   (host, ['--world', str(self.root / 'world'), '--check'], 'cannot be combined'),
                                   (launcher, ['--mount', 'terminal-demo', '--arg', 'other=1'], '--arg is MOUNT=TEXT'),
                                   (launcher, ['--mount', 'terminal-demo', '--check'], 'unrecognized arguments'),
                                   (launcher, ['--', 'unexpected'], 'require --terminal')):
            result = subprocess.run([sys.executable, str(tool), '--extras-root', str(self.root), *flags],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 2, result.stderr)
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
        for flag in ('--mount', '--arg', '--extras-root', '--world', '--terminal'):
            self.assertIn(flag, result.stdout)
        # The launcher starts a world. Checks, the editor wire and host hooks are x/eden-host's.
        for flag in ('--debug', '--srs', '--codex', '--mash-root', '--hand', '--list-mounts', '--check', '--wire-port'):
            self.assertNotIn(flag, result.stdout)
        result = subprocess.run([sys.executable, str(launcher.with_name('eden-host')), '--help'], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0)
        for flag in ('--check', '--wire-port'):
            self.assertIn(flag, result.stdout)
        result = subprocess.run([sys.executable, str(launcher), '--srs'], capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)


if __name__ == '__main__':
    unittest.main()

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
from eden_mounts import select, host_arguments, file_mounts, prepare, runtime_literal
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

    def test_resume_requires_a_recognized_checkpoint_and_preserves_older_snapshots(self):
        loader = importlib.machinery.SourceFileLoader('eden_launcher', str(Path(__file__).with_name('eden')))
        launcher = importlib.util.module_from_spec(importlib.util.spec_from_loader('eden_launcher', loader))
        loader.exec_module(launcher)
        self.assertFalse(launcher.held_world(None))
        self.assertFalse(launcher.held_world(self.root))
        snap = self.root / 'snap'
        snap.mkdir()
        arena = snap / 'arena.dat'
        arena.write_bytes(b'keep me')
        for marker in (None, 'world.json', 'io/eden/world'):
            if marker:
                old = self.root / marker
                old.parent.mkdir(parents=True, exist_ok=True)
                old.write_text('{}')
            with self.assertRaisesRegex(ValueError, 'older world'):
                launcher.held_world(self.root)
            self.assertEqual(arena.read_bytes(), b'keep me')
            if marker:
                old.unlink()
        status = self.root / 'io/eden/status'
        for phase in ('saved', 'ready', 'failed'):
            status.write_text(phase)
            self.assertTrue(launcher.held_world(self.root))
        status.write_text('')
        with self.assertRaisesRegex(ValueError, 'Incomplete'):
            launcher.held_world(self.root)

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

    def test_a_detached_dependency_only_works_if_already_installed(self):
        self.bag('consumer', dependencies=['shared'])
        with self.assertRaisesRegex(ValueError, 'Unknown mount: shared'):
            select(self.root, ['consumer'])
        prepared = select(self.root, ['shared', 'consumer'], installed=['shared'])
        self.assertEqual([m.name for m in prepared], ['consumer'])

    def test_initial_world_is_private_and_bound_to_inputs(self):
        from test_runner import initial_key, initial_snapshot
        source = self.bag('example')
        kernel = self.root / 'kernel'
        kernel.mkdir()
        self.bag('other')
        asset = source / 'sample.txt'
        asset.write_text('seed')
        def key(layer='image1', compiler='P6', port=8130, names=('example', 'other')):
            return initial_key(kernel, layer, compiler, port, select(self.root, names))
        first = key()
        for other in (key(layer='image2'), key(compiler='P5'), key(port=8131), key(names=('other', 'example'))):
            self.assertNotEqual(first, other)
        cache = self.root / 'cache'
        def launch(name):
            work = self.root / name
            work.mkdir()
            arena = work / 'snap/arena.dat'
            def build():
                arena.parent.mkdir()
                arena.write_bytes(asset.read_bytes())
            return initial_snapshot(cache, key(), work, build), arena
        hit, live = launch('first')
        self.assertFalse(hit)
        live.write_text('private edit')
        hit, other = launch('next')
        self.assertTrue(hit)
        self.assertEqual(other.read_text(), 'seed')
        asset.write_text('changed')
        def failed():
            raise RuntimeError('publication failed')
        with self.assertRaisesRegex(RuntimeError, 'publication failed'):
            initial_snapshot(cache, key(), self.root / 'failed', failed)
        self.assertFalse((cache / key()).exists())
        self.assertTrue((cache / first / 'arena.dat').is_file())
        hit, updated = launch('updated')
        self.assertFalse(hit)
        self.assertEqual(updated.read_text(), 'changed')
        self.assertEqual(live.read_text(), 'private edit')
        self.assertFalse((cache / first).exists())

    @unittest.skipUnless(os.environ.get('WISP'), 'Native descriptor check requires WISP')
    def test_native_launch_and_opaque_helm(self):
        import test_runner as runner
        bag = self.bag('example')
        mount = select(self.root, ['example'])[0]
        hosts = host_arguments([(mount, bag, ['session token'], None)])
        facts = [17, 8130, 'P6', hosts, '', 0, [], []]
        source = runner.ROOT / 'src'
        work = self.root / 'worker'
        template = Path(os.environ['TEST_TEMPLATE']) if os.environ.get('TEST_TEMPLATE') else runner.stage(os.environ['WISP'], False, 60)
        runner.copy_template(template, work / 'snap')
        fixture = Path(__file__).with_suffix('.rvr').read_text()
        script = fixture + f'\n(#run (check {runtime_literal(facts)}))\n'
        command = [os.environ['WISP'], '--file-root', str(source), 'snap', 'root', '_']
        code, complete, _ = runner.run_process(command, work, script, 60)
        log = (work / 'out.log').read_text()
        self.assertTrue(complete, log)
        self.assertEqual(code, 0, log)
        self.assertIn('"EDEN-MOUNT-ABI-PASS"', log)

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
                             (['--repl', '--foil-repl'], 'not allowed with argument'),
                             (['--terminal', 'terminal-demo', '--foil-repl'], 'mutually exclusive'),
                             (['--foil-repl', '--check'], 'cannot be combined'),
                             (['--world', str(self.root / 'world'), '--foil-repl'], 'currently supports HTTP'),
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
        for flag in ('--mount', '--extras-root', '--world', '--wire-port', '--terminal'):
            self.assertIn(flag, result.stdout)
        for flag in ('--debug', '--srs', '--codex', '--mash-root', '--hand', '--list-mounts'):
            self.assertNotIn(flag, result.stdout)
        result = subprocess.run([sys.executable, str(launcher), '--srs'], capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)


if __name__ == '__main__':
    unittest.main()

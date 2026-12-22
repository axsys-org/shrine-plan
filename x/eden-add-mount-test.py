"""A mount is a record of the world: a start adds a mount to a kept world and takes a changed descriptor.

Set WISP and run this file. It keeps one disposable world and starts it four times.
"""
import importlib.util
import json
import os
from pathlib import Path
import shutil
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location('eden_kill_test', ROOT / 'x/eden-kill-test.py')
harness = importlib.util.module_from_spec(spec)
spec.loader.exec_module(harness)
NODE, HOME = harness.NODE, f'/{harness.NODE}/user/add_mount_test'


@unittest.skipUnless(os.environ.get('WISP'), 'Set WISP for the native mount test')
class AddMountTest(unittest.TestCase):
    def test_a_start_adds_a_mount_and_takes_a_changed_descriptor(self):
        (ROOT / '.check').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='eden-add-mount-', dir=ROOT / '.check') as temporary:
            # The world reads a copy of the two mounts, which the test edits.
            extras = Path(temporary) / 'extras'
            for name in ('probe', 'mcp'):
                shutil.copytree(ROOT / 'extras/mounts' / name, extras / 'mounts' / name)
            world = harness.World(Path(temporary) / 'world', harness.free_port(), ('probe',), extras=extras)
            status = world.directory / 'io/eden/status'
            def settled_probe():
                # HTTP can serve the last accepted tape while a new scan runs.
                deadline = time.monotonic() + 90
                while '"EDEN-RESUMED"' not in (world.directory / 'out.log').read_text(errors='replace'):
                    if time.monotonic() >= deadline:
                        self.fail('Startup scans did not finish')
                    time.sleep(.05)
                return world.tool('read', path=f'/{NODE}/io/fs/probe', care='x')['reference']

            try:
                world.boot()
                self.assertEqual(world.put('make', HOME + '/kept', 7), 200)
                self.assertEqual(world.request('POST', '/mcp', '{}')[0], 404)
                world.stop()

                # A mount named at a later start is added. The world keeps what it had.
                world.mounts = ('mcp',)
                world.boot()
                self.assertEqual(status.read_text(), 'ready')
                self.assertFalse((world.directory / 'io/eden/world').exists())
                self.assertFalse((world.directory / 'io/eden/ready').exists())
                self.assertIn('ready', json.dumps(world.tool('read', path=f'/{NODE}/io/eden', care='x')))
                self.assertIn('probe.foil', json.dumps(world.tool('read', path=f'/{NODE}/tap/probe', care='y')))
                self.assertEqual(world.read(HOME + '/kept')[0], 200)
                held = world.tool('read', path=f'/{NODE}/io/fs/mcp', care='x')
                self.assertIn('mcp_mount', json.dumps(held))
                world.stop()

                # A changed descriptor is taken at the next start, with no mount named.
                descriptor = extras / 'mounts/probe/mount.json'
                changed = json.loads(descriptor.read_text())
                changed['description'] = 'taken at this start'
                descriptor.write_text(json.dumps(changed))
                world.mounts = ()
                world.boot()
                self.assertEqual(world.read(HOME + '/kept')[0], 200)
                held = world.tool('read', path=f'/{NODE}/io/fs/probe', care='x')
                self.assertIn('taken at this start', json.dumps(held))
                before = settled_probe()
                world.stop()

                # A byte-identical restart must preserve the source record.
                world.boot()
                self.assertEqual(settled_probe(), before)
                world.stop()

                # A source change without a descriptor change still reaches the tape.
                (descriptor.parent / 'added.txt').write_text('new file')
                world.boot()
                self.assertNotEqual(settled_probe(), before)
                self.assertIn('added.txt', json.dumps(world.tool('read', path=f'/{NODE}/tap/probe', care='y')))
                world.stop()

                # The published applications and their routes survive detaching the source.
                (extras / 'mounts').rename(extras / 'offline')
                world.boot()
                self.assertEqual(world.read(HOME + '/kept')[0], 200)
                self.assertIn('probe.foil', json.dumps(world.tool('read', path=f'/{NODE}/tap/probe', care='y')))
            finally:
                world.stop()


if __name__ == '__main__':
    unittest.main()

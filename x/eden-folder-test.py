"""A world follows a folder as a publisher: a card names the folder, and the folder foot lands what changes.

Set WISP and run this file. It keeps one disposable world.
"""
import importlib.util
import os
from pathlib import Path
import shutil
import tempfile
import time
import unittest
import urllib.parse

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location('eden_kill_test', ROOT / 'x/eden-kill-test.py')
harness = importlib.util.module_from_spec(spec)
spec.loader.exec_module(harness)
NODE = harness.NODE
CARD = f'/{NODE}/io/files/docs'


@unittest.skipUnless(os.environ.get('WISP'), 'Set WISP for the native folder test')
class FolderTest(unittest.TestCase):
    def test_a_folder_is_followed_as_a_publisher(self):
        (ROOT / '.check').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='eden-folder-', dir=ROOT / '.check') as temporary:
            extras = Path(temporary) / 'extras'
            for name in ('probe', 'mcp'):
                shutil.copytree(ROOT / 'extras/mounts' / name, extras / 'mounts' / name)
            # The runtime reads the mounts folder as /mounts, so a folder beside the mounts is one it may read.
            docs = extras / 'mounts/docs'
            docs.mkdir()
            (docs / 'a.txt').write_text('first')
            (docs / 'b.txt').write_text('second')
            world = harness.World(Path(temporary) / 'world', harness.free_port(), ('probe', 'mcp'), extras=extras)

            def head():
                held = world.tool('read', path=CARD, care='x')
                return int(held.get('properties', {}).get('/head') or 0)

            def stands_at(want):
                started = time.monotonic()
                while head() != want:
                    self.assertLess(time.monotonic() - started, 30, f'the folder stands at {head()}, not {want}')
                    time.sleep(.05)
                return time.monotonic() - started

            try:
                world.boot()
                # Following a folder is one record: the card that names it.
                made = world.request('POST', '/probe/make', urllib.parse.urlencode({'path': CARD, 'folder': 'mounts/docs'}))
                self.assertEqual(made[0], 200, made)
                stands_at(1)
                (docs / 'b.txt').write_text('second, changed')
                print(f'a changed file landed in {stands_at(2):.2f} s', flush=True)
                (docs / 'a.txt').unlink()
                stands_at(3)
                # The same folder again is no change.
                time.sleep(1)
                self.assertEqual(head(), 3)
                world.stop()
                # A restart publishes nothing when the folder is as the world holds it, and the difference when not.
                world.boot()
                time.sleep(1)
                self.assertEqual(head(), 3)
                world.stop()
                (docs / 'c.txt').write_text('third')
                world.boot()
                stands_at(4)
            finally:
                world.stop()


if __name__ == '__main__':
    unittest.main()

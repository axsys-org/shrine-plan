"""A mount is a record of the world: a start adds a mount to a kept world and takes a changed descriptor.

Set WISP and run this file. It keeps one disposable world and starts it three times.
"""
import importlib.util
import json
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
            said = world.directory / 'io/eden/world'
            try:
                world.boot()
                self.assertEqual(world.put('make', HOME + '/kept', 7), 200)
                self.assertEqual(world.request('POST', '/mcp', '{}')[0], 404)
                world.stop()

                # A mount named at a later start is added. The world keeps what it had. This one is in a folder
                # that the host grants by name.
                granted = Path(temporary) / 'elsewhere'
                shutil.move(extras / 'mounts/mcp', granted)
                world.mounts = (f'mcp={granted}',)
                world.boot()
                # The world says what it holds, in its own folder.
                told = json.loads(said.read_text())
                self.assertEqual(dict(told, mounts=sorted(told['mounts'])),
                                 {'node': '/' + NODE, 'port': world.port, 'mounts': ['mcp', 'probe']})
                self.assertEqual(world.read(HOME + '/kept')[0], 200)
                held = world.tool('read', path=f'/{NODE}/io/fs/mcp', care='x')
                self.assertIn('mcp_mount', json.dumps(held))
                world.stop()

                # A descriptor that changed while the world was down is taken after the start, with no mount named.
                descriptor = extras / 'mounts/probe/mount.json'
                changed = json.loads(descriptor.read_text())
                changed['description'] = 'taken at this start'
                descriptor.write_text(json.dumps(changed))
                world.mounts = (f'mcp={granted}',)
                world.boot()
                self.assertEqual(world.read(HOME + '/kept')[0], 200)
                deadline = time.monotonic() + 30
                while 'taken at this start' not in json.dumps(world.tool('read', path=f'/{NODE}/io/fs/probe', care='x')):
                    self.assertLess(time.monotonic(), deadline, 'the world did not take the changed descriptor')
                    time.sleep(.2)

                # A mount is added by writing the card of its folder. The mount it needs is taken from beside it.
                for name, needs, source in (
                        ('tinier', [], '- stdlib/base\n\n+ tinier_mount\n  + word\n    ^ str\n    "tiny"\n'),
                        ('tiny', ['tinier'],
                         '- stdlib/runtime\n- namespace\n- stdlib/base\n- tinier_mount\n\n+ tiny_mount\n  + http\n'
                         '    \\ files=row[[str nat]] state=namespace\n    ^ http_foot/config\n    = plan\n'
                         '        \\ request=http_foot/request now=nat\n        ^ http_foot/action\n'
                         '        | ./reply (http_driver/response 200 tinier_mount/word)\n'
                         '    | http_foot/add_routes [(http_foot/route "/tiny" plan)] http_foot/empty\n')):
                    folder = extras / 'mounts' / name
                    folder.mkdir()
                    (folder / f'{name}.foil').write_text(source)
                    declared = dict(version=1, name=name, dependencies=needs, modules={f'{name}_mount': f'{name}.foil'})
                    if needs:
                        declared.update(routes=['/tiny'], http=dict(module='tiny_mount', entry=['tiny_mount', 'http']))
                    (folder / 'mount.json').write_text(json.dumps(declared))

                def tiny(want):
                    deadline = time.monotonic() + 60
                    while world.request('GET', '/tiny/ok') != want:
                        self.assertLess(time.monotonic(), deadline, f'the world answers {world.request("GET", "/tiny/ok")}')
                        time.sleep(.2)

                self.assertEqual(world.request('GET', '/tiny/ok')[0], 404)
                card = urllib.parse.urlencode({'path': f'/{NODE}/io/files/tiny', 'folder': 'mounts/tiny'})
                self.assertEqual(world.request('POST', '/probe/make', card)[0], 200)
                tiny((200, 'tiny'))
                # The world asks the folder for a new file, and the folder foot writes it.
                extra = extras / 'mounts/tiny/extra'
                ask = urllib.parse.urlencode({'path': f'/{NODE}/our/tiny/extra', 'text': 'hello'})
                self.assertEqual(world.request('POST', '/probe/make', ask)[0], 200)
                deadline = time.monotonic() + 30
                while not extra.exists() or world.read(f'/{NODE}/our/tiny/extra')[0] != 404:
                    self.assertLess(time.monotonic(), deadline, 'the folder foot did not answer the ask')
                    time.sleep(.2)
                self.assertEqual(extra.read_text(), 'hello')
                # The same ask again saw no file, and the folder holds one now: it is refused and stays.
                self.assertEqual(world.request('POST', '/probe/make', ask.replace('hello', 'again'))[0], 200)
                deadline = time.monotonic() + 30
                while world.read(f'/{NODE}/our/tiny/extra')[1].get('slots') != 2:
                    self.assertLess(time.monotonic(), deadline, 'the folder foot did not refuse the ask')
                    time.sleep(.2)
                self.assertEqual(extra.read_text(), 'hello')
                # It is removed by removing the card: its routes go.
                gone = urllib.parse.urlencode({'path': f'/{NODE}/io/files/tiny'})
                self.assertEqual(world.request('POST', '/probe/cull', gone)[0], 200)
                deadline = time.monotonic() + 60
                while world.request('GET', '/tiny/ok')[0] != 404:
                    self.assertLess(time.monotonic(), deadline, 'the removed mount still serves')
                    time.sleep(.2)
            finally:
                world.stop()


if __name__ == '__main__':
    unittest.main()

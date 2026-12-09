"""An edited mount file is served without a restart: the world follows its mounts' folders.

Set WISP and run this file. It keeps one disposable world, edits a handler and an asset of the probe mount on disk,
and waits for the world to serve each new answer. It prints how long each change took.
"""
import importlib.util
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
NODE = harness.NODE
LIMIT = float(os.environ.get('EDEN_LIVE_RELOAD_LIMIT', '30'))


@unittest.skipUnless(os.environ.get('WISP'), 'Set WISP for the native live-reload test')
class LiveReloadTest(unittest.TestCase):
    def test_an_edited_file_is_served_without_a_restart(self):
        (ROOT / '.check').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='eden-live-', dir=ROOT / '.check') as temporary:
            extras = Path(temporary) / 'extras'
            for name in ('probe', 'mcp'):
                shutil.copytree(ROOT / 'extras/mounts' / name, extras / 'mounts' / name)
            source = extras / 'mounts/probe/probe.foil'
            world = harness.World(Path(temporary) / 'world', harness.free_port(), ('probe', 'mcp'), extras=extras)

            def answer(route='probe'):
                return world.request('GET', f'/{route}/ok?path=/{NODE}')[1]

            def served(want, route='probe'):
                """Seconds until the world answers want."""
                started = time.monotonic()
                while answer(route) != want:
                    self.assertLess(time.monotonic() - started, LIMIT, f'the world still answers {answer(route)!r}')
                    time.sleep(.02)
                return time.monotonic() - started

            try:
                world.boot()
                self.assertEqual(answer(), 'ok')
                boots = world.boots
                took = []
                text = 'ok'
                for round in range(1, 6):
                    # A second between edits, as a person saves; the last two follow at once.
                    time.sleep(1.2 if round < 4 else 0)
                    new = f'ok {round}'
                    source.write_text(source.read_text().replace(f'(http_driver/response 200 "{text}")',
                                                                 f'(http_driver/response 200 "{new}")'))
                    took.append(served(new))
                    text = new
                print('edit to served, seconds: ' + ', '.join(f'{seconds:.2f}' for seconds in took), flush=True)
                # A source that does not compile keeps the last answer, and the next good edit is served.
                good = source.read_text()
                source.write_text(good + '\n+ broken\n  ^ missing_type\n  0\n')
                time.sleep(4)
                self.assertEqual(answer(), text)
                source.write_text(good.replace(f'"{text}"', '"mended"'))
                print(f'mended after a broken edit: {served("mended"):.2f} s', flush=True)
                # A changed declaration is taken like any other file: the mount gets a second route.
                declaration = extras / 'mounts/probe/mount.json'
                declared = declaration.read_text()
                self.assertIn('"/probe"\n', declared)
                declaration.write_text(declared.replace('"/probe"\n', '"/probe",\n    "/second"\n'))
                source.write_text(source.read_text()
                                  .replace('? (equal url "/probe/ok")',
                                           '? (equal url "/second/ok") (./reply (http_driver/response 200 "second"))\n'
                                           '        ? (equal url "/probe/ok")')
                                  .replace('[(http_foot/route "/probe" plan)]',
                                           '[(http_foot/route "/probe" plan) (http_foot/route "/second" plan)]'))
                print(f'a route added by the declaration: {served("second", "second"):.2f} s', flush=True)
                # A declaration that is not well formed is not taken, and the last one keeps serving.
                good = declaration.read_text()
                declaration.write_text(good.replace('"version": 1', '"version": 2'))
                time.sleep(4)
                self.assertEqual(answer('second'), 'second')
                declaration.write_text(good)
                source.write_text(source.read_text().replace('"second"', '"second again"'))
                print(f'served after a refused declaration: {served("second again", "second"):.2f} s', flush=True)
                self.assertEqual(world.boots, boots)
                self.assertIsNone(world.launcher.poll())
            finally:
                world.stop()


if __name__ == '__main__':
    unittest.main()

"""Artifact cache validity and real-runtime edit/failure regression probes."""
import concurrent.futures
import json
import os
from pathlib import Path
import runpy
import shutil
import tempfile
import unittest
from unittest.mock import patch

import test_artifact_cache as cache
import test_runner as runner


class InputTests(unittest.TestCase):
    def test_content_keys_cover_external_system_owner_and_adapter_inputs(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source, template = root / 'src', root / 'base'
            template.mkdir()
            (template / 'ready').write_text('compiler')
            files = {'foil/example.foil': '+ example 1', 'foil/sys/types.foil': '+ type 1',
                     'foil/modules.tsv': 'owners', 'spec/openrouter.json': '{}',
                     'reaver/foil-test-cache.rvr': '(#module helper)',
                     'reaver/foil-test-runner.rvr': 'runner', 'reaver/helper.rvr': 'helper',
                     'reaver/unrelated-tests.rvr': 'unrelated',
                     'hs/Plan.hs': 'module Plan where', 'foil/README.md': '# Foil'}
            for name, content in files.items():
                path = source / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(content)
            with patch.object(runner, 'compiler_key', return_value='compiler'):
                initial, hashes = cache.inputs(source, template, 'wisp')
                for name in files:
                    path = source / name
                    stamp = path.stat()
                    path.write_text(files[name] + ' changed')
                    os.utime(path, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
                    key, after = cache.inputs(source, template, 'wisp')
                    if name == 'foil/example.foil':
                        self.assertEqual(key, initial)
                        self.assertNotEqual(after, hashes)
                    elif name in ('reaver/unrelated-tests.rvr', 'hs/Plan.hs', 'foil/README.md'):
                        self.assertEqual((key, after), (initial, hashes), name)
                    else:
                        self.assertNotEqual(key, initial, name)
                    path.write_text(files[name])
                (source / 'foil/example.foil').unlink()
                key, after = cache.inputs(source, template, 'wisp')
                self.assertEqual(key, initial)
                self.assertNotIn('example', after)
            with patch.object(runner, 'compiler_key', return_value='different'):
                with self.assertRaisesRegex(RuntimeError, 'Frozen compiler'):
                    cache.inputs(source, template, 'wisp')

    def test_frozen_compiler_key_matches_stage_and_ignores_mtime(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            shutil.copytree(runner.ROOT / 'src', root / 'src')
            runtime = root / 'wisp'
            runtime.write_bytes(b'fake runtime')
            expected = runner.compiler_key(str(runtime))
            self.assertEqual(expected, runner.compiler_key(str(runtime), root / 'src'))
            path = root / 'src/reaver/foil-new-env.rvr'
            stamp = path.stat()
            path.write_text(path.read_text() + '\n;; changed\n')
            os.utime(path, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
            self.assertNotEqual(expected, runner.compiler_key(str(runtime), root / 'src'))


@unittest.skipUnless(os.environ.get('WISP'), 'set WISP for real-runtime cache probes')
class RuntimeTests(unittest.TestCase):
    def test_edits_failures_isolation_and_concurrent_readers(self):
        # Isolate both compiler and artifact caches from developer runs.
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for name in ('src', 'x'):
                shutil.copytree(runner.ROOT / name, root / name, ignore=shutil.ignore_patterns('__pycache__'))
            profile = runpy.run_path(str(root / 'x/profile-tests'))
            fixtures = profile['fixtures']
            wisp = os.environ['WISP']
            with patch.object(runner, 'ROOT', root):
                base = runner.stage(wisp, False, 180)
                fixtures(root, 40, 1, 'native')
                source = root / 'src'
                sequence = 0
                def run(kind='native', passed=True):
                    nonlocal sequence
                    work = root / f'worker-{sequence}'
                    sequence += 1
                    work.mkdir()
                    shutil.copytree(source, work / 'src')
                    suite = dict(name=kind, kind=kind, target='profile_suite', group='suite')
                    result = runner.run_group([suite], wisp, base, work, 180, incremental=True)
                    self.assertEqual(result['passed'], passed, result)
                    return result
                def values(result, expected):
                    rows = [r for r in result['records'] if r[0] == 'pass']
                    self.assertEqual([r[3:] for r in rows], [(str(expected), str(expected))])
                cold = run()
                self.assertGreater(cold['artifact_cache']['compiled'], 2)
                values(cold, 41)
                # Repeated executions and native/docs share compilation products.
                warm = run()
                self.assertTrue(warm['artifact_cache']['hit'])
                values(warm, 41)
                self.assertTrue(run('docs')['artifact_cache']['hit'])
                namespace = root / '.check/test-artifacts' / cold['artifact_cache']['key']
                current = lambda: json.loads((namespace / 'current.json').read_text())
                committed = current()
                prepared = namespace / committed['generation']
                self.assertNotIn('(runner:run', (prepared / 'input').read_text())
                # Mutating a disposable cloned execution arena cannot taint the cache.
                disposable = root / 'disposable-arena/snap'
                cache.clone_prepared(warm['artifact_cache'], disposable)
                (disposable / 'arena.dat').write_bytes(b'discarded worker')
                values(run(), 41)
                dep = source / 'foil/profile_dep.foil'
                stamp = dep.stat()
                fixtures(root, 40, 2, 'native')
                os.utime(dep, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
                changed = run()
                self.assertEqual(changed['artifact_cache']['compiled'], 2)
                self.assertEqual(sorted(changed['artifact_cache']['dirty']), ['profile_dep', 'profile_suite'])
                values(changed, 42)
                fixtures(root, 41, 2, 'native')
                changed = run()
                self.assertEqual(changed['artifact_cache']['compiled'], 1)
                self.assertEqual(changed['artifact_cache']['dirty'], ['profile_suite'])
                values(changed, 43)
                # A source deletion fails atomically, preserving the old pointer.
                committed = current()
                saved = dep.read_text()
                dep.unlink()
                with self.assertRaisesRegex(RuntimeError, 'preparation failed'):
                    cache.prepare(wisp, base, source, ['profile_suite'], root / 'bad/snap', 180)
                self.assertEqual(current(), committed)
                dep.write_text(saved)
                self.assertTrue(run()['artifact_cache']['hit'])
                # Incompatible type edits are legal in fresh fixture worlds.
                dep.write_text(saved + '+ token\n  : value=nat\n')
                self.assertEqual(run()['artifact_cache']['compiled'], 2)
                dep.write_text(saved + '+ token\n  : value=str\n')
                self.assertEqual(run()['artifact_cache']['compiled'], 2)
                # A second requested root reuses the same dependency artifacts.
                (source / 'foil/profile_other.foil').write_text('- profile_dep\n+ observed | profile_bump 0\n')
                added = cache.prepare(wisp, base, source, ['profile_suite', 'profile_other'],
                                      root / 'other/snap', 180)
                self.assertEqual(added['compiled'], 1)
                self.assertTrue(run()['artifact_cache']['hit'])
                # Assertion failures are executed again on a compilation hit.
                suite = source / 'foil/profile_suite.foil'
                suite.write_text(suite.read_text().replace('(add (profile_bump 0) 41)', '999'))
                failed = run(passed=False)
                again = run(passed=False)
                self.assertTrue(again['artifact_cache']['hit'])
                self.assertEqual(failed['records'], again['records'])
                # Concurrent writers serialize pointer updates without losing
                # either root's artifacts. Each starts from the last commit.
                names = ['profile_parallel_a', 'profile_parallel_b']
                for name in names:
                    (source / 'foil' / (name + '.foil')).write_text('- profile_dep\n+ observed | profile_bump 0\n')
                with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
                    futures = [pool.submit(cache.prepare, wisp, base, source, [name],
                                           root / f'parallel-{i}/snap', 180) for i, name in enumerate(names)]
                    self.assertEqual([f.result()['compiled'] for f in futures], [1, 1])
                self.assertTrue(cache.prepare(wisp, base, source, names, root / 'parallel-both/snap', 180)['hit'])


if __name__ == '__main__':
    unittest.main()

import json
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest.mock import patch

import test_phase_profile as profile
import test_runner as runner


LOG = '''("TEST-PHASE-BEGIN" "runtime.group" "suite" 0)
("TEST-PHASE-BEGIN" "module.load" "fixture" 10)
("TEST-PHASE-END" "module.load" "fixture" 30)
("TEST-PHASE-BEGIN" "execute" "fixture" 40)
("TEST-PHASE-BEGIN" "case.execute" "fixture/case" 50)
("TEST-PHASE-END" "case.execute" "fixture/case" 60)
("TEST-PHASE-END" "execute" "fixture" 80)
("TEST-PHASE-END" "runtime.group" "suite" 100)
'''


class PhaseTests(unittest.TestCase):
    def test_nested_exclusive_times_partition_worker(self):
        rows = profile.parse(LOG)
        self.assertEqual(rows[3]['parent'], 2)
        self.assertAlmostEqual(rows[0]['exclusive_seconds'], 40e-9)
        self.assertAlmostEqual(sum(r['exclusive_seconds'] for r in rows), 100e-9)

    def test_incomplete_mismatched_duplicate_and_backward_records_fail(self):
        for log in [LOG.rsplit('\n', 2)[0], LOG + LOG,
                    LOG.replace('"case.execute" "fixture/case" 60', '"wrong" "fixture/case" 60'),
                    LOG.replace('"fixture" 30', '"fixture" 5'),
                    LOG + '("TEST-PHASE-BEGIN" "bad")\n', '']:
            with self.subTest(log=log), self.assertRaises(ValueError):
                profile.parse(log)

    def test_multiline_records_and_cord_timestamps(self):
        log = LOG.replace('"suite" 100', '"suite"\n  "d"')
        self.assertEqual(profile.parse(log)[0]['end_ns'], 100)

    def test_filter_retains_timing_records_without_affecting_test_verdict(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'out.log'
            path.write_text('arbitrary compiler output\n' + LOG.replace('"suite" 100', '"suite"\n  100') +
                            '("TEST" "pass" "fixture" "~:module" "~:" "~:")\n"TEST-RUN-DONE"\n')
            filtered = runner.report_log(path)
            self.assertNotIn('arbitrary', filtered)
            self.assertEqual(len(profile.parse(filtered)), 4)
            self.assertTrue(runner.verdict(filtered, 0)[0])

    def test_instrumentation_is_confined_to_frozen_adapter(self):
        with tempfile.TemporaryDirectory() as temp:
            reaver = Path(temp) / 'reaver'
            reaver.mkdir()
            source = runner.ROOT / 'src/reaver/foil-test-runner.rvr'
            before = source.read_bytes()
            shutil.copy2(source, reaver / source.name)
            shutil.copy2(source.with_name('foil-test-cache.rvr'), reaver / 'foil-test-cache.rvr')
            profile.instrument(temp)
            self.assertEqual(source.read_bytes(), before)
            text = (reaver / source.name).read_text()
            self.assertIn('(deps:prepare cache [mod])', text)
            self.assertIn('(publication:compile plan cache)', text)
            self.assertIn('(Seq (foldl step cache mods) 0)', text)
            with self.assertRaises(ValueError):
                profile.instrument(temp)

    def test_bad_measurement_cannot_report_a_passing_worker(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            def copy(_source, target):
                target.mkdir(parents=True)
            def execute(_command, directory, source, _timeout):
                self.assertIn('(test_measure:begin "module.load" "fixture")', source)
                (directory / 'out.log').write_text(
                    '("TEST" "pass" "fixture" "~:module" "~:" "~:")\n"TEST-RUN-DONE"\n')
                return 0, True, .1
            suite = dict(name='fixture', target='fixture', group='suite', kind='reaver')
            with patch.object(runner, 'copy_template', copy), patch.object(runner, 'run_process', execute):
                result = runner.run_group([suite], 'wisp', root, root, 1, phase_timings=True)
            self.assertFalse(result['passed'])
            self.assertIn('error', result['phases'])
            self.assertTrue((root / 'suite/phases.trace.json').exists())

    def test_measured_shared_fixture_remains_single_and_cases_remain_explicit(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            captured = []
            def copy(_source, target):
                target.mkdir(parents=True)
            def execute(_command, directory, source, _timeout):
                captured.append(source)
                (directory / 'out.log').write_text(LOG +
                    '("TEST" "pass" "first" "~:module" "~:" "~:")\n' +
                    '("TEST" "pass" "second" "~:module" "~:" "~:")\n"TEST-RUN-DONE"\n')
                return 0, True, .1
            suites = [dict(name=name, target=name, group='suite', kind='reaver',
                           entrypoint='check', fixture=['fixture', 'create']) for name in ['first', 'second']]
            with patch.object(runner, 'copy_template', copy), patch.object(runner, 'run_process', execute):
                result = runner.run_group(suites, 'wisp', root, root, 1, phase_timings=True)
            self.assertTrue(result['passed'])
            source = captured[0]
            self.assertEqual(source.count('(test_fixture_0_module:create 0)'), 1)
            self.assertEqual(source.count('test_measure:timed "fixture.setup"'), 1)
            self.assertEqual(source.count('test_measure:timed "entrypoint.execute"'), 2)
            self.assertIn('(first:check test_fixture_0)', source)
            self.assertIn('(second:check test_fixture_0)', source)


if __name__ == '__main__':
    unittest.main()

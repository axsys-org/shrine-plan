"""Validate timing attribution and reject incomplete or ambiguous measurements."""
import json
from pathlib import Path
import tempfile
import unittest

import devex_reload_profile as profile


INTERVALS = [
    ('reload.exchange', 0, 10000),
    ('candidate.build', 100, 9000),
    ('candidate.prepare', 200, 8000),
    ('core.rebuild', 300, 7000),
    ('core.prepare_plan', 400, 1000),
    ('core.compile_and_check', 1100, 5000),
    ('compile.modules', 1500, 4500),
    ('core.ice', 5100, 5200),
    ('core.publish', 5300, 6900),
    ('compatibility.interfaces', 8100, 8300),
    ('namespace.validate', 8400, 8500),
    ('bindings.force', 8600, 8800),
    ('commit.persist', 9100, 9500),
    ('commit.dispatch', 9600, 9800),
]


def log(intervals=INTERVALS):
    # The runtime emits a span on completion, not in start-time order.
    return '\n'.join(f'("DEVEX-PHASE" "{name}" {start} {end})'
                     for name, start, end in sorted(intervals, key=lambda r: r[2]))


class TimingTests(unittest.TestCase):
    def test_module_counts_require_one_record_and_decode_cords(self):
        self.assertEqual(profile.workload('(\"CORE-RELOAD\" 0 \"A\")'),
                         dict(compiled_modules=0, reused_modules=65))
        for text in ('', '(\"CORE-RELOAD\" 0 9)\n(\"CORE-RELOAD\" 0 9)'):
            with self.assertRaises(ValueError):
                profile.workload(text)

    def test_nested_exclusive_times_partition_exchange(self):
        rows = profile.parse(log())
        self.assertEqual(rows[0]['name'], 'reload.exchange')
        self.assertAlmostEqual(rows[0]['exclusive_seconds'], 500 / 1e9)
        self.assertAlmostEqual(sum(r['exclusive_seconds'] for r in rows), rows[0]['seconds'])
        compiler = next(r for r in rows if r['name'] == 'compile.modules')
        self.assertEqual(rows[compiler['parent']]['name'], 'core.compile_and_check')

    def test_bad_clock_and_crossing_spans_are_rejected(self):
        for interval in [('bad.clock', 3, 2), ('crossing', 4400, 6000)]:
            with self.subTest(interval=interval), self.assertRaises(ValueError):
                profile.parse(log(INTERVALS + [interval]))

    def test_missing_duplicate_and_malformed_records_are_rejected(self):
        for text in (log(INTERVALS[1:]), log(INTERVALS + [INTERVALS[-1]]),
                     log() + '\n("DEVEX-PHASE" "broken" 1)'):
            with self.subTest(text=text), self.assertRaises(ValueError):
                profile.parse(text)

    def test_multiline_and_cord_encoded_timestamps(self):
        self.assertEqual(profile.number('"AB"'), 16961)
        self.assertEqual(profile.number('16961'), 16961)
        multiline = log().replace('"candidate.build" 100 9000', '"candidate.build"\n  "d" 9000')
        rows = profile.parse(multiline)
        self.assertEqual(next(r for r in rows if r['name'] == 'candidate.build')['start_ns'], 100)

    def test_trace_keeps_duration_and_repeated_request_identity(self):
        samples = [dict(event_id=7, scenario='edit', client_seconds=.001, phases=profile.parse(log()))]
        with tempfile.TemporaryDirectory() as folder:
            profile.save(folder, samples)
            data = json.loads((Path(folder) / 'reload-phases.trace.json').read_text())
            exchange = next(e for e in data['traceEvents'] if e['name'] == 'reload.exchange')
            self.assertEqual(exchange['dur'], 10)
            self.assertEqual(exchange['args']['event_id'], 7)
            self.assertIn('compile.modules', (Path(folder) / 'reload-phases.md').read_text())


if __name__ == '__main__':
    unittest.main()

#!/usr/bin/env python3
"""Unit and smoke tests for the Foil compiler performance metric suite."""
from __future__ import annotations

import shutil
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))

from analysis import (  # noqa: E402
    analyze_scaling_suite,
    compare_runs,
    fit_exponential,
    fit_power_law,
    render_comparison_markdown,
    render_csv,
    render_markdown,
)
from benchmarks import CORPUS_BENCHMARKS, SCALING_SUITES  # noqa: E402
from instrument import instrument_sources  # noqa: E402
from runner import (  # noqa: E402
    _aggregate_samples,
    decode_nat,
    parse_perf_log,
)


class GeneratorTests(unittest.TestCase):
    def test_all_scaling_generators_produce_valid_text(self) -> None:
        self.assertGreaterEqual(len(SCALING_SUITES), 15)
        for spec in SCALING_SUITES:
            self.assertTrue(spec.sizes, f"{spec.name} has empty sizes")
            self.assertTrue(spec.quick_sizes, f"{spec.name} has empty quick_sizes")
            for n in spec.sizes:
                src = spec.generator(n)
                self.assertIsInstance(src, str)
                self.assertGreater(len(src), 20, f"{spec.name}({n}) too short")
                if spec.name == "feature_syntax_next":
                    self.assertTrue(src.startswith("~~ next\n"))

    def test_all_corpus_modules_exist(self) -> None:
        for spec in CORPUS_BENCHMARKS:
            path = ROOT / "src" / "foil" / f"{spec.module}.foil"
            self.assertTrue(path.is_file(), f"Missing corpus file: {path}")


class InstrumentationAnchorTests(unittest.TestCase):
    def test_instrument_sources_cleanly_patches_repo_copy(self) -> None:
        with tempfile.TemporaryDirectory(prefix="perf-foil-test-") as td:
            src_copy = Path(td) / "src"
            reaver_dst = src_copy / "reaver"
            reaver_dst.mkdir(parents=True)
            for fname in (
                "foil-new-types.rvr",
                "foil-new-elab.rvr",
                "foil-lower.rvr",
                "foil-new-env.rvr",
                "foil-source.rvr",
            ):
                shutil.copy2(ROOT / "src" / "reaver" / fname, reaver_dst / fname)
            instrument_sources(src_copy)
            self.assertTrue((reaver_dst / "perf-probe.rvr").is_file())
            self.assertIn("perf-world-stats", (reaver_dst / "foil-new-types.rvr").read_text())
            self.assertIn("head.builtins", (reaver_dst / "foil-new-env.rvr").read_text())


class ParserAndDecoderTests(unittest.TestCase):
    def test_decode_nat_variants(self) -> None:
        self.assertEqual(decode_nat("0"), 0)
        self.assertEqual(decode_nat("12345"), 12345)
        self.assertEqual(decode_nat('"d"'), 100)
        self.assertEqual(decode_nat('"X"'), 88)
        self.assertEqual(decode_nat(r'"<\n"'), 2620)
        self.assertEqual(decode_nat(r'"q\n"'), 2673)

    def test_parse_multiline_and_nested_module_log(self) -> None:
        log = "\n".join([
            '("PERF-CASE" "begin" "demo:10" 0)',
            '("PERF-MOD" "enter"',
            '  "perf_bench/demo_10")',
            '("PERF-MOD" "read-enter"',
            '  "perf_bench/demo_10")',
            '("PERF" "parse.read" 100)',
            '("PERF-CNT" "source_bytes" 500)',
            '("PERF" "parse.rex" 2000)',
            '("PERF-MOD" "read-exit"',
            '  "perf_bench/demo_10")',
            '("PERF-MOD" "norm-enter"',
            '  "perf_bench/demo_10")',
            '("PERF" "parse.normalize" 50)',
            '("PERF-MOD" "norm-exit"',
            '  "perf_bench/demo_10")',
            '("PERF" "head.builtins" 500)',
            '("PERF" "parse.sast" 400)',
            '("PERF" "parse.check_decls" 20)',
            # Nested child module compile inside imports.resolve
            '("PERF-MOD" "enter" "dep_mod")',
            '("PERF" "parse.sast" 999)',
            '("PERF" "compile.total" 1500)',
            '("PERF-MOD" "exit" "dep_mod")',
            '("PERF" "imports.resolve" 1600)',
            '("PERF" "head.build" 300)',
            '("PERF" "elab.init" 200)',
            '("PERF" "elab.e-elab-decls" 1000)',
            '("PERF-CNT" "type_world_overlays" 7)',
            '("PERF" "perf.counters" 150)',
            '("PERF" "phase.elaborate" 1200)',
            '("PERF" "phase.materialize" 100)',
            '("PERF" "phase.delta" 50)',
            '("PERF" "lower.l-keys" 100)',
            '("PERF" "phase.lower" 250)',
            '("PERF" "lore.capture" 30)',
            '("PERF" "finalize" 10)',
            '("PERF-CNT" "sast_decls" 10)',
            '("PERF-CNT" "own_keys" 15)',
            '("PERF" "perf.counters" 80)',
            '("PERF" "compile.total" 4810)',
            '("PERF-MOD" "exit"',
            '  "perf_bench/demo_10")',
            '("PERF-CASE" "end" "demo:10" 0)',
        ])
        samples = parse_perf_log(log)
        self.assertEqual(len(samples), 1)
        rec = samples[0]
        self.assertEqual(rec.module, "perf_bench/demo_10")
        self.assertEqual(rec.child_modules, ["dep_mod"])
        # elab-side perf.counters (150us) subtracted from phase.elaborate and compile.total
        self.assertEqual(rec.phases_us["phase.elaborate"], 1050)
        self.assertEqual(rec.pure_compile_us, 4660)
        self.assertEqual(rec.total_us, 2150 + 4660)
        self.assertEqual(rec.counters["type_world_overlays"], 7)
        self.assertEqual(rec.counters["sast_decls"], 10)
        agg = _aggregate_samples(samples)
        self.assertEqual(agg["counters"]["derived_entries"], 5)


class AnalysisTests(unittest.TestCase):
    def test_power_law_and_exponential_fits(self) -> None:
        xs = [10.0, 20.0, 40.0, 80.0]
        lin = fit_power_law(xs, [100.0 * x for x in xs])
        assert lin is not None
        self.assertAlmostEqual(lin["exponent"], 1.0, places=2)
        self.assertEqual(lin["classification"], "~O(N)")

        quad = fit_power_law(xs, [5.0 * x * x for x in xs])
        assert quad is not None
        self.assertAlmostEqual(quad["exponent"], 2.0, places=2)
        self.assertEqual(quad["classification"], "~O(N^2)")

        ds = [2.0, 4.0, 6.0, 8.0, 10.0]
        exp = fit_exponential(ds, [10.0 * (2.0 ** d) for d in ds])
        assert exp is not None
        self.assertAlmostEqual(exp["base"], 2.0, places=2)
        self.assertGreater(exp["r2"], 0.999)

    def test_compare_and_render(self) -> None:
        def make_point(n: int, total: int, elab: int) -> dict:
            return {
                "param": n,
                "module": f"m_{n}",
                "source_lines": n * 4,
                "total_us": {"median": total, "min": total, "max": total, "samples": [total]},
                "pure_compile_us": {"median": total, "min": total, "max": total},
                "buckets": {
                    "parse": {"median_us": 1000, "pct": 10.0},
                    "imports_head": {"median_us": 1000, "pct": 10.0},
                    "elaborate": {"median_us": elab, "pct": 60.0},
                    "materialize": {"median_us": 500, "pct": 5.0},
                    "lower": {"median_us": 1000, "pct": 10.0},
                    "finalize": {"median_us": 500, "pct": 5.0},
                },
                "phases": {
                    "phase.elaborate": {"median_us": elab, "min_us": elab, "max_us": elab},
                    "elab.e-elab-decls": {"median_us": elab, "min_us": elab, "max_us": elab},
                },
                "counters": {"sast_decls": n, "own_keys": n},
                "accounting": {"unaccounted_pct": 0.0},
            }

        base = {
            "metadata": {"git_rev": "aaa", "iterations": 1, "warmup": 0, "quick": True},
            "scaling": [{
                "name": "s1",
                "category": "baseline",
                "description": "desc",
                "param_name": "n",
                "points": [make_point(10, 10000, 6000), make_point(20, 20000, 12000)],
            }],
        }
        curr = {
            "metadata": {"git_rev": "bbb", "iterations": 1, "warmup": 0, "quick": True},
            "scaling": [{
                "name": "s1",
                "category": "baseline",
                "description": "desc",
                "param_name": "n",
                "points": [make_point(10, 10000, 6000), make_point(20, 26000, 18000)],
            }],
        }
        an = analyze_scaling_suite(base["scaling"][0])
        self.assertEqual(an["power_law"]["classification"], "~O(N)")
        diff = compare_runs(base, curr, threshold_pct=10.0)
        self.assertEqual(len(diff["regressions"]), 1)
        self.assertEqual(diff["regressions"][0]["key"], "s1:20")
        self.assertEqual(diff["regressions"][0]["top_mover_phase"], "phase.elaborate")
        self.assertIn("s1:20", render_comparison_markdown(diff))
        self.assertIn("# Foil Compiler Performance Metrics Report", render_markdown(base))
        self.assertIn("total_us", render_csv(base))


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Foil compiler performance metric suite CLI.

Examples:
  ./perf/foil/run.py list
  ./perf/foil/run.py run --quick
  ./perf/foil/run.py run --only poly_infer_nested poly_explicit_nested
  ./perf/foil/run.py run --corpus-only --iterations 3
  ./perf/foil/run.py run --check-overhead --out perf/foil/results/baseline.json
  ./perf/foil/run.py compare perf/foil/results/baseline.json perf/foil/results/latest.json
"""
from __future__ import annotations

import argparse
import json
import os
import platform
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))

from analysis import (  # noqa: E402
    compare_runs,
    enrich_report,
    render_comparison_markdown,
    render_csv,
    render_markdown,
)
from benchmarks import (  # noqa: E402
    CORPUS_BENCHMARKS,
    CORPUS_BY_NAME,
    SCALING_BY_NAME,
    SCALING_SUITES,
)
from instrument import ensure_staged, find_wisp  # noqa: E402
from runner import (  # noqa: E402
    measure_instrumentation_overhead,
    run_corpus_benchmarks,
    run_scaling_suite,
)


def _git_info() -> tuple[str, bool]:
    try:
        rev = subprocess.check_output(
            ["git", "rev-parse", "--short=12", "HEAD"], cwd=ROOT, text=True
        ).strip()
        dirty = bool(
            subprocess.check_output(
                ["git", "status", "--porcelain", "src/"], cwd=ROOT, text=True
            ).strip()
        )
        return rev, dirty
    except (subprocess.SubprocessError, OSError):
        return "unknown", False


def cmd_list(_args: argparse.Namespace) -> int:
    print("Scaling suites:")
    for s in SCALING_SUITES:
        print(f"  {s.name:<26} [{s.category:<12}] sizes={list(s.sizes)}  {s.description}")
    print("\nCorpus benchmarks:")
    for c in CORPUS_BENCHMARKS:
        print(f"  {c.name:<26} [{c.tier:<8}] mod={c.module:<22} {c.description}")
    return 0


def cmd_run(args: argparse.Namespace) -> int:
    wisp = find_wisp(args.wisp)
    snap_dir, staged_src = ensure_staged(
        wisp, instrumented=True, fresh=args.fresh_stage, timeout=args.timeout
    )

    selected_scaling = []
    selected_corpus = []

    if args.only:
        for name in args.only:
            if name in SCALING_BY_NAME:
                selected_scaling.append(SCALING_BY_NAME[name])
            elif name in CORPUS_BY_NAME:
                selected_corpus.append(CORPUS_BY_NAME[name])
            elif name in ("baseline", "polymorphism", "features", "imports", "frontend"):
                selected_scaling.extend(s for s in SCALING_SUITES if s.category == name)
            elif name == "corpus":
                selected_corpus.extend(c for c in CORPUS_BENCHMARKS if c.tier != "heavy")
            else:
                print(f"Unknown benchmark or category: {name}", file=sys.stderr)
                return 2
    else:
        if not args.corpus_only:
            selected_scaling = list(SCALING_SUITES)
        if not args.scaling_only:
            if args.quick:
                selected_corpus = [c for c in CORPUS_BENCHMARKS if c.tier == "quick"]
            elif args.include_heavy:
                selected_corpus = list(CORPUS_BENCHMARKS)
            else:
                selected_corpus = [c for c in CORPUS_BENCHMARKS if c.tier != "heavy"]

    # Deduplicate preserving order
    selected_scaling = list(dict.fromkeys(selected_scaling))
    selected_corpus = list(dict.fromkeys(selected_corpus))

    rev, dirty = _git_info()
    payload: dict[str, Any] = {
        "schema_version": 1,
        "metadata": {
            "git_rev": rev,
            "git_dirty": dirty,
            "timestamp_utc": datetime.now(timezone.utc).isoformat(),
            "wisp": wisp,
            "platform": platform.platform(),
            "cpu_count": os.cpu_count(),
            "python": platform.python_version(),
            "iterations": args.iterations,
            "warmup": args.warmup,
            "quick": args.quick,
        },
        "scaling": [],
        "corpus": None,
        "overhead": None,
    }

    if args.check_overhead:
        print("Measuring instrumentation overhead...", file=sys.stderr, flush=True)
        payload["overhead"] = measure_instrumentation_overhead(
            wisp, snap_dir, staged_src, iterations=args.iterations, timeout=args.timeout
        )

    for spec in selected_scaling:
        print(f"Running scaling suite: {spec.name}...", file=sys.stderr, flush=True)
        res = run_scaling_suite(
            spec,
            wisp,
            snap_dir,
            staged_src,
            quick=args.quick,
            iterations=args.iterations,
            warmup=args.warmup,
            timeout=args.timeout,
        )
        payload["scaling"].append(res)
        last = res["points"][-1]
        print(
            f"  done {spec.name}: max({spec.param_name}={last['param']}) = "
            f"{last['total_us']['median'] / 1000:.2f} ms ({res['wall_seconds']:.1f}s wall)",
            file=sys.stderr,
            flush=True,
        )

    if selected_corpus:
        print(
            f"Running corpus suite ({len(selected_corpus)} modules)...",
            file=sys.stderr,
            flush=True,
        )
        cres = run_corpus_benchmarks(
            selected_corpus,
            wisp,
            snap_dir,
            staged_src,
            iterations=args.iterations,
            warmup=args.warmup,
            timeout=args.timeout,
        )
        payload["corpus"] = cres
        for m in cres["modules"]:
            print(
                f"  corpus {m['module']:<24} = {m['total_us']['median'] / 1000:8.2f} ms "
                f"(unacct {m['accounting']['unaccounted_pct']:+.1f}%)",
                file=sys.stderr,
                flush=True,
            )

    enrich_report(payload)

    out_path = Path(args.out) if args.out else HERE / "results" / "latest.json"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(payload, indent=2) + "\n")

    md_path = out_path.with_suffix(".md")
    md_text = render_markdown(payload)
    md_path.write_text(md_text)

    csv_path = out_path.with_suffix(".csv")
    csv_path.write_text(render_csv(payload))

    print(f"\nWrote:\n  JSON: {out_path}\n  MD:   {md_path}\n  CSV:  {csv_path}", file=sys.stderr)
    return 0


def cmd_report(args: argparse.Namespace) -> int:
    data = json.loads(Path(args.input).read_text())
    enrich_report(data)
    md = render_markdown(data)
    if args.out:
        Path(args.out).write_text(md)
    else:
        print(md)
    return 0


def cmd_compare(args: argparse.Namespace) -> int:
    base = json.loads(Path(args.baseline).read_text())
    curr = json.loads(Path(args.current).read_text())
    diff = compare_runs(base, curr, threshold_pct=args.threshold)
    md = render_comparison_markdown(diff)
    if args.out:
        Path(args.out).write_text(md)
    else:
        print(md)
    if args.fail_on_regression and diff["regressions"]:
        return 1
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Foil compiler performance metric suite")
    sub = p.add_subparsers(dest="cmd", required=True)

    sub.add_parser("list", help="List available scaling suites and corpus benchmarks")

    pr = sub.add_parser("run", help="Run compiler performance benchmarks")
    pr.add_argument("--wisp", help="Path to wisp binary (default: WISP, PATH, or nix develop .#eden)")
    pr.add_argument("--quick", action="store_true", help="Run reduced point counts and quick corpus tier")
    pr.add_argument("--scaling-only", action="store_true", help="Run only synthetic scaling suites")
    pr.add_argument("--corpus-only", action="store_true", help="Run only real repository corpus modules")
    pr.add_argument("--include-heavy", action="store_true", help="Include heavy corpus modules (stdlib/runtime)")
    pr.add_argument("--only", nargs="+", help="Run only named suites, categories, or corpus benchmarks")
    pr.add_argument("--iterations", type=int, default=3, help="Measured iterations per benchmark point")
    pr.add_argument("--warmup", type=int, default=1, help="Warmup iterations before timing")
    pr.add_argument("--timeout", type=float, default=1800, help="Per-batch timeout in seconds")
    pr.add_argument("--fresh-stage", action="store_true", help="Force rebuild of the staged instrumented snapshot")
    pr.add_argument("--check-overhead", action="store_true", help="Measure instrumentation overhead against uninstrumented snapshot")
    pr.add_argument("--out", help="Output JSON path (default: perf/foil/results/latest.json); also writes .md and .csv")

    prep = sub.add_parser("report", help="Re-render Markdown report from a saved JSON run")
    prep.add_argument("input", help="Input JSON result file")
    prep.add_argument("--out", help="Write Markdown to file instead of stdout")

    pc = sub.add_parser("compare", help="Compare two saved JSON runs and flag regressions")
    pc.add_argument("baseline", help="Baseline JSON file")
    pc.add_argument("current", help="Current JSON file")
    pc.add_argument("--threshold", type=float, default=10.0, help="Regression/improvement threshold percentage")
    pc.add_argument("--fail-on-regression", action="store_true", help="Exit 1 if any regression exceeds threshold")
    pc.add_argument("--out", help="Write comparison Markdown to file instead of stdout")
    return p


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    if args.cmd == "list":
        return cmd_list(args)
    if args.cmd == "run":
        return cmd_run(args)
    if args.cmd == "report":
        return cmd_report(args)
    if args.cmd == "compare":
        return cmd_compare(args)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())

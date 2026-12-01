"""Wisp execution driver and structured telemetry parser for Foil perf metrics."""
from __future__ import annotations

import ast
import os
import re
import shutil
import statistics
import sys
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "x"))
import test_runner as tr  # noqa: E402

from benchmarks import (  # noqa: E402
    CORPUS_BY_NAME,
    IMPORT_SURFACE_TIERS,
    SCALING_BY_NAME,
    CorpusSpec,
    ScalingSpec,
)
from instrument import ensure_staged  # noqa: E402

# Phase groups in pipeline order (non-overlapping exclusive phases).
TOP_LEVEL_PHASES: tuple[str, ...] = (
    "parse.read",
    "parse.rex",
    "parse.normalize",
    "head.builtins",
    "parse.sast",
    "parse.check_decls",
    "imports.resolve",
    "head.build",
    "elab.init",
    "phase.elaborate",
    "phase.materialize",
    "phase.delta",
    "phase.lower",
    "lore.capture",
    "finalize",
)

ELAB_SUBPHASES: tuple[str, ...] = (
    "elab.e-crefs",
    "elab.e-seed-types",
    "elab.e-refine-types",
    "elab.e-derive-sums",
    "elab.e-seed-values",
    "elab.e-elab-decls",
    "elab.e-wf",
    "elab.e-extend",
    "elab.e-retain",
)

LOWER_SUBPHASES: tuple[str, ...] = (
    "lower.l-keys",
    "lower.l-ir",
    "lower.l-foldapp",
    "lower.l-codegen",
    "lower.l-pin",
    "lower.l-insert",
)

COARSE_BUCKETS: dict[str, tuple[str, ...]] = {
    "parse": ("parse.read", "parse.rex", "parse.normalize", "parse.sast", "parse.check_decls"),
    "imports_head": ("head.builtins", "imports.resolve", "head.build", "elab.init"),
    "elaborate": ("phase.elaborate",),
    "materialize": ("phase.materialize",),
    "lower": ("phase.delta", "phase.lower"),
    "finalize": ("lore.capture", "finalize"),
}

_ATOM = tr.ATOM
_RE_CASE = re.compile(
    r'^\("PERF-CASE"\s+' + _ATOM + r'\s+' + _ATOM + r'\s+' + _ATOM + r'\s*\)', re.M
)
_RE_MOD = re.compile(r'^\("PERF-MOD"\s+' + _ATOM + r'\s+' + _ATOM + r'\s*\)', re.M)
_RE_PERF = re.compile(r'^\("PERF"\s+' + _ATOM + r'\s+' + _ATOM + r'\s*\)', re.M)
_RE_CNT = re.compile(r'^\("PERF-CNT"\s+' + _ATOM + r'\s+' + _ATOM + r'\s*\)', re.M)
_RE_RAW = re.compile(r'^\("PERF-RAW"\s+' + _ATOM + r'\s+' + _ATOM + r'\s*\)', re.M)


def decode_nat(token: str) -> int:
    """Decode a PLAN atom printed either as decimal digits or as a little-endian cord."""
    if token.startswith('"'):
        # Reaver printer doubles embedded quotes (`""`) and uses standard C escapes (`\n`, `\\`).
        quoted = '"' + token[1:-1].replace('""', '\\"') + '"'
        return int.from_bytes(ast.literal_eval(quoted).encode("latin1"), "little")
    return int(token)


def _unfold_records(log: str) -> list[str]:
    """Join Wisp pretty-printer indented continuation lines into single-line records."""
    records: list[str] = []
    cur: list[str] = []
    for line in log.splitlines():
        if line and line[0].isspace():
            if cur:
                cur.append(line.strip())
        else:
            if cur:
                records.append(" ".join(cur))
            cur = [line]
    if cur:
        records.append(" ".join(cur))
    return records


@dataclass
class SampleRecord:
    case_id: str
    iteration: int
    module: str
    phases_us: dict[str, int] = field(default_factory=dict)
    counters: dict[str, int] = field(default_factory=dict)
    child_modules: list[str] = field(default_factory=list)
    total_us: int = 0
    pure_compile_us: int = 0
    counter_overhead_us: int = 0

    def to_dict(self) -> dict[str, Any]:
        return {
            "case_id": self.case_id,
            "iteration": self.iteration,
            "module": self.module,
            "total_us": self.total_us,
            "pure_compile_us": self.pure_compile_us,
            "counter_overhead_us": self.counter_overhead_us,
            "phases_us": dict(self.phases_us),
            "counters": dict(self.counters),
            "child_modules": list(self.child_modules),
        }


def parse_perf_log(log: str) -> list[SampleRecord]:
    """Parse structured PERF-CASE / PERF-MOD / PERF / PERF-CNT events from Wisp output."""
    samples: list[SampleRecord] = []
    current_case: tuple[str, int] | None = None
    # Stack of active modules inside current_case: [(mod_name, phases, counters, children)]
    mod_stack: list[dict[str, Any]] = []
    # Read/norm phases emitted right before compile-inner for a module inside current_case
    pending_read: dict[str, dict[str, Any]] = {}
    active_read_mod: str | None = None
    completed_root: SampleRecord | None = None

    for line in _unfold_records(log):
        if line.startswith('("PERF-CASE"'):
            m = _RE_CASE.match(line)
            if not m:
                continue
            tag = tr.decode_atom(m[1])
            case_id = tr.decode_atom(m[2])
            iteration = decode_nat(m[3])
            if tag == "begin":
                current_case = (case_id, iteration)
                mod_stack = []
                pending_read = {}
                active_read_mod = None
                completed_root = None
            elif tag == "end":
                if current_case is None or current_case != (case_id, iteration):
                    raise RuntimeError(f"Mismatched PERF-CASE end: {case_id} #{iteration}")
                if completed_root is None:
                    raise RuntimeError(
                        f"Case {case_id} iter {iteration} produced no module compile event"
                    )
                samples.append(completed_root)
                current_case = None
                completed_root = None
            continue

        if current_case is None:
            continue

        if line.startswith('("PERF-MOD"'):
            m = _RE_MOD.match(line)
            if not m:
                continue
            tag = tr.decode_atom(m[1])
            mod = tr.decode_atom(m[2])
            if tag in ("read-enter", "norm-enter"):
                active_read_mod = mod
                if not (mod_stack and mod_stack[-1]["module"] == mod):
                    pending_read.setdefault(mod, {"phases": {}, "counters": {}})
            elif tag in ("read-exit", "norm-exit"):
                active_read_mod = None
            elif tag == "enter":
                frame = {
                    "module": mod,
                    "phases": {},
                    "counters": {},
                    "children": [],
                    "child_total_us": 0,
                }
                if mod in pending_read:
                    pr = pending_read.pop(mod)
                    frame["phases"].update(pr["phases"])
                    frame["counters"].update(pr["counters"])
                mod_stack.append(frame)
            elif tag == "exit":
                if not mod_stack or mod_stack[-1]["module"] != mod:
                    raise RuntimeError(f"Unbalanced PERF-MOD exit for {mod}")
                frame = mod_stack.pop()
                phases = frame["phases"]
                counters = frame["counters"]
                elab_counter_us = frame.get("elab_counter_us", 0)
                counter_us = phases.pop("perf.counters", 0)
                compile_total_raw = phases.get("compile.total", 0)
                # Only elab-side perf.counters ran inside t-start..t-end (compile-inner's
                # own perf.counters runs AFTER t-end).
                pure_compile_us = max(0, compile_total_raw - elab_counter_us)
                if "phase.elaborate" in phases and elab_counter_us:
                    phases["phase.elaborate"] = max(0, phases["phase.elaborate"] - elab_counter_us)
                read_us = (
                    phases.get("parse.read", 0)
                    + phases.get("parse.rex", 0)
                    + phases.get("parse.normalize", 0)
                )
                total_us = read_us + pure_compile_us
                if mod_stack:
                    parent = mod_stack[-1]
                    parent["children"].append(mod)
                    parent["child_total_us"] += total_us
                else:
                    completed_root = SampleRecord(
                        case_id=current_case[0],
                        iteration=current_case[1],
                        module=mod,
                        phases_us=phases,
                        counters=counters,
                        child_modules=frame["children"],
                        total_us=total_us,
                        pure_compile_us=pure_compile_us,
                        counter_overhead_us=counter_us,
                    )
            continue

        if line.startswith('("PERF"'):
            m = _RE_PERF.match(line)
            if not m:
                continue
            phase = tr.decode_atom(m[1])
            us = decode_nat(m[2])
            if active_read_mod is not None and not (
                mod_stack and mod_stack[-1]["module"] == active_read_mod
            ):
                pr = pending_read[active_read_mod]["phases"]
                pr[phase] = pr.get(phase, 0) + us
            elif mod_stack:
                frame = mod_stack[-1]
                if phase == "perf.counters" and "phase.elaborate" not in frame["phases"]:
                    frame["elab_counter_us"] = frame.get("elab_counter_us", 0) + us
                frame["phases"][phase] = frame["phases"].get(phase, 0) + us
            continue

        if line.startswith('("PERF-CNT"'):
            m = _RE_CNT.match(line)
            if not m:
                continue
            name = tr.decode_atom(m[1])
            val = decode_nat(m[2])
            if active_read_mod is not None and not (
                mod_stack and mod_stack[-1]["module"] == active_read_mod
            ):
                pending_read[active_read_mod]["counters"][name] = val
            elif mod_stack:
                mod_stack[-1]["counters"][name] = val
            continue

    return samples


def _rvr_str(s: str) -> str:
    return tr.rvr_string(s)


def _run_wisp_script(
    wisp: str,
    snap_dir: Path,
    staged_src: Path,
    script: str,
    extra_foil_files: dict[str, str] | None = None,
    timeout: float = 900,
) -> tuple[str, float]:
    """Run a Reaver script against an isolated copy of the staged snapshot and src tree."""
    work = Path(tempfile.mkdtemp(prefix="perf-run-", dir=ROOT / ".check" / "perf-foil"))
    try:
        tr.copy_snapshot(snap_dir, work / "snap")
        # Copy staged src without symlinks (Wisp's --file-root rejects symlinks outside root).
        src_copy = work / "src"
        if extra_foil_files:
            shutil.copytree(staged_src, src_copy)
            for rel_mod, content in extra_foil_files.items():
                target = src_copy / "foil" / f"{rel_mod}.foil"
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text(content)
            file_root = src_copy
        else:
            file_root = staged_src

        code, complete, wall_secs = tr.run_process(
            [wisp, "--file-root", str(file_root), "snap", "root", "_"],
            work,
            script,
            timeout,
        )
        log = (work / "out.log").read_text(errors="replace")
        if code or not complete or '"PERF-BATCH-DONE"' not in log or tr.ERROR.search(log):
            # Preserve work dir on failure for inspection.
            raise RuntimeError(
                f"Wisp perf batch failed (code={code}, complete={complete}, {wall_secs:.1f}s); "
                f"inspect {work}/out.log"
            )
        shutil.rmtree(work, ignore_errors=True)
        return log, wall_secs
    except BaseException:
        raise


def _aggregate_samples(samples: list[SampleRecord]) -> dict[str, Any]:
    """Compute median/min/max phase timings, coarse buckets, percentages, and accounting."""
    if not samples:
        raise ValueError("Cannot aggregate empty sample list")
    totals = [s.total_us for s in samples]
    pure_totals = [s.pure_compile_us for s in samples]
    all_phases = sorted({p for s in samples for p in s.phases_us})

    phases_summary: dict[str, dict[str, float | int]] = {}
    for ph in all_phases:
        vals = [s.phases_us.get(ph, 0) for s in samples]
        phases_summary[ph] = {
            "median_us": int(round(statistics.median(vals))),
            "min_us": min(vals),
            "max_us": max(vals),
            "samples_us": vals,
        }

    med_total = int(round(statistics.median(totals)))
    buckets: dict[str, dict[str, float | int]] = {}
    for bname, members in COARSE_BUCKETS.items():
        b_vals = [sum(s.phases_us.get(m, 0) for m in members) for s in samples]
        b_med = int(round(statistics.median(b_vals)))
        buckets[bname] = {
            "median_us": b_med,
            "pct": round(100.0 * b_med / med_total, 2) if med_total > 0 else 0.0,
        }

    # Verify phase accounting: sum of top-level exclusive phases vs total_us.
    sum_top = sum(phases_summary.get(p, {}).get("median_us", 0) for p in TOP_LEVEL_PHASES)
    unaccounted_us = med_total - sum_top
    unaccounted_pct = round(100.0 * unaccounted_us / med_total, 2) if med_total > 0 else 0.0

    # Verify sub-phase accounting inside elaborate and lower.
    sum_elab_sub = sum(phases_summary.get(p, {}).get("median_us", 0) for p in ELAB_SUBPHASES)
    elab_med = int(phases_summary.get("phase.elaborate", {}).get("median_us", 0))
    sum_lower_sub = sum(phases_summary.get(p, {}).get("median_us", 0) for p in LOWER_SUBPHASES)
    lower_med = int(phases_summary.get("phase.lower", {}).get("median_us", 0))

    # Counters are deterministic across identical compiles; take first sample's values.
    counters = dict(samples[0].counters)
    # Add derived counters useful for analysis.
    sast_decls = counters.get("sast_decls", 0)
    own_keys = counters.get("own_keys", 0)
    counters["derived_entries"] = max(0, own_keys - sast_decls)

    return {
        "module": samples[0].module,
        "iterations": len(samples),
        "total_us": {
            "median": med_total,
            "min": min(totals),
            "max": max(totals),
            "samples": totals,
        },
        "pure_compile_us": {
            "median": int(round(statistics.median(pure_totals))),
            "min": min(pure_totals),
            "max": max(pure_totals),
        },
        "counter_overhead_us": int(round(statistics.median(s.counter_overhead_us for s in samples))),
        "buckets": buckets,
        "phases": phases_summary,
        "counters": counters,
        "child_modules": samples[0].child_modules,
        "accounting": {
            "top_level_sum_us": sum_top,
            "unaccounted_us": unaccounted_us,
            "unaccounted_pct": unaccounted_pct,
            "elab_sub_sum_us": sum_elab_sub,
            "elab_total_us": elab_med,
            "lower_sub_sum_us": sum_lower_sub,
            "lower_total_us": lower_med,
        },
    }


def _rvr_preamble() -> str:
    return (
        "(#bind std (#module std))\n"
        "(#import std)\n"
        "(#bind reef (#module reef))\n"
        "(#import reef)\n"
        "(#bind driver (#module foil-new-env))\n"
        "(#bind source (#module foil-source))\n"
        "(#bind fixture (#module foil-test-context))\n"
        "(#bind pub (#module foil-publication))\n"
        "(#bind bootstrap (#module foil-bootstrap))\n"
        "(define (bench-one case-id mod dep-cache warmups iters)\n"
        "  (define ctx (fixture:files dep-cache [mod]))\n"
        "  (define (do-warm i)\n"
        "    (If (Ge i warmups) 0\n"
        "      (let ((r (source:compile ctx dep-cache mod)))\n"
        "        (DeepSeq (_1 r) (do-warm (Inc i))))))\n"
        "  (define (do-iter i)\n"
        "    (If (Ge i iters) 0\n"
        "      (let* ((_b (print (\"PERF-CASE\" \"begin\" case-id i)))\n"
        "             (r (Seq _b (source:compile ctx dep-cache mod)))\n"
        "             (_f (DeepSeq (_1 r) 0))\n"
        "             (_e (Seq _f (print (\"PERF-CASE\" \"end\" case-id i)))))\n"
        "        (Seq _e (do-iter (Inc i))))))\n"
        "  (Seq (do-warm 0) (do-iter 0)))\n"
    )


def run_scaling_suite(
    spec: ScalingSpec,
    wisp: str,
    snap_dir: Path,
    staged_src: Path,
    *,
    quick: bool = False,
    iterations: int = 3,
    warmup: int = 1,
    timeout: float = 900,
) -> dict[str, Any]:
    """Run all sizes of a single scaling suite in one isolated Wisp session."""
    sizes = spec.quick_sizes if quick else spec.sizes
    extra_files: dict[str, str] = {}
    lines = [_rvr_preamble()]

    if spec.name == "feature_import_surface":
        # Progressive import surface: warm up each tier's dependency once, then measure
        # the exact same tiny leaf module with dependencies pre-cached.
        lines.append("(define (run-all z)")
        lines.append("  (define cache0 driver:empty-foil-cache)")
        prev_cache = "cache0"
        for idx, tier in enumerate(sizes):
            _, label, imps = IMPORT_SURFACE_TIERS[tier]
            mod = f"perf_bench/import_surface_{tier}_{label}"
            src_text = spec.generator(tier)
            extra_files[mod] = src_text
            case_id = f"{spec.name}:{tier}"
            next_cache = f"cache_{idx + 1}"
            if imps:
                imp_list = " ".join(_rvr_str(m) for m in imps)
                lines.append(
                    f"  (define {next_cache} "
                    f"(foldl (lambda (c m) (_0 (source:compile (fixture:files c [m]) c m))) "
                    f"{prev_cache} [{imp_list}]))"
                )
            else:
                lines.append(f"  (define {next_cache} {prev_cache})")
            lines.append(
                f"  (bench-one {_rvr_str(case_id)} {_rvr_str(mod)} {next_cache} {warmup} {iterations})"
            )
            prev_cache = next_cache
        lines.append("  1)")
        lines.append('(Seq (run-all 0) (print "PERF-BATCH-DONE"))')
    else:
        lines.append("(define (run-all z)")
        lines.append("  (define dep-cache driver:empty-foil-cache)")
        for n in sizes:
            mod = f"perf_bench/{spec.name}_{n}"
            extra_files[mod] = spec.generator(n)
            case_id = f"{spec.name}:{n}"
            lines.append(
                f"  (bench-one {_rvr_str(case_id)} {_rvr_str(mod)} dep-cache {warmup} {iterations})"
            )
        lines.append("  1)")
        lines.append('(Seq (run-all 0) (print "PERF-BATCH-DONE"))')

    script = "\n".join(lines) + "\n"
    log, wall_secs = _run_wisp_script(wisp, snap_dir, staged_src, script, extra_files, timeout=timeout)
    parsed = parse_perf_log(log)

    by_case: dict[str, list[SampleRecord]] = {}
    for rec in parsed:
        by_case.setdefault(rec.case_id, []).append(rec)

    points: list[dict[str, Any]] = []
    for n in sizes:
        case_id = f"{spec.name}:{n}"
        recs = by_case.get(case_id, [])
        if len(recs) != iterations:
            raise RuntimeError(
                f"Expected {iterations} samples for {case_id}, got {len(recs)}"
            )
        agg = _aggregate_samples(recs)
        src_text = extra_files[recs[0].module]
        point: dict[str, Any] = {
            "param": n,
            "source_lines": src_text.count("\n"),
            **agg,
        }
        if spec.name == "feature_import_surface":
            _, label, imps = IMPORT_SURFACE_TIERS[n]
            point["tier_label"] = label
            point["imports"] = list(imps)
        points.append(point)

    return {
        "name": spec.name,
        "kind": "scaling",
        "category": spec.category,
        "description": spec.description,
        "param_name": spec.param_name,
        "expected_growth": spec.expected_growth,
        "wall_seconds": round(wall_secs, 3),
        "points": points,
    }


def run_corpus_benchmarks(
    specs: list[CorpusSpec],
    wisp: str,
    snap_dir: Path,
    staged_src: Path,
    *,
    iterations: int = 3,
    warmup: int = 1,
    timeout: float = 1800,
) -> dict[str, Any]:
    """Run real repository corpus modules with dependencies pre-cached (exclusive per-module cost)."""
    lines = [_rvr_preamble()]
    sys_specs = [s for s in specs if s.module.startswith("sys/")]
    user_specs = [s for s in specs if not s.module.startswith("sys/")]

    if sys_specs:
        lines.extend([
            "(define (bench-sys-one case-id ctx mod dep-cache warmups iters)",
            "  (define (do-warm i)",
            "    (If (Ge i warmups) 0",
            "      (let ((r (source:compile ctx dep-cache mod)))",
            "        (DeepSeq (_1 r) (do-warm (Inc i))))))",
            "  (define (do-iter i)",
            "    (If (Ge i iters) 0",
            '      (let* ((_b (print ("PERF-CASE" "begin" case-id i)))',
            "             (r (Seq _b (source:compile ctx dep-cache mod)))",
            "             (_f (DeepSeq (_1 r) 0))",
            '             (_e (Seq _f (print ("PERF-CASE" "end" case-id i)))))',
            "        (Seq _e (do-iter (Inc i))))))",
            "  (Seq (do-warm 0) (do-iter 0)))",
        ])

    lines.append("(define (run-corpus z)")
    if sys_specs:
        lines.append("  (define sys-plan (pub:prepare-system fixture:compiler source:read-module bootstrap:system-roots))")
        lines.append("  (define sys-ctx (pub:compilation-context sys-plan))")
        lines.append("  (define sc0 driver:empty-foil-cache)")
        prev_sys = "sc0"
        for idx, spec in enumerate(sys_specs):
            warm_var = f"sw_{idx}"
            dep_var = f"sd_{idx}"
            next_sys = f"sc_{idx + 1}"
            m = _rvr_str(spec.module)
            cid = _rvr_str(spec.name)
            lines.append(f"  (define {warm_var} (source:compile sys-ctx {prev_sys} {m}))")
            lines.append(f"  (define {dep_var} (DeepSeq (_1 {warm_var}) (driver:remove-foil-cache {m} (_0 {warm_var}))))")
            extra_warm = max(0, warmup - 1)
            lines.append(f"  (bench-sys-one {cid} sys-ctx {m} {dep_var} {extra_warm} {iterations})")
            lines.append(f"  (define {next_sys} (_0 {warm_var}))")
            prev_sys = next_sys

    lines.append("  (define c0 driver:empty-foil-cache)")
    prev_cache = "c0"
    for idx, spec in enumerate(user_specs):
        warm_var = f"w_{idx}"
        dep_var = f"d_{idx}"
        next_cache = f"c_{idx + 1}"
        m = _rvr_str(spec.module)
        cid = _rvr_str(spec.name)
        # 1. Warm compile (also populates any uncached dependencies into warm_var).
        lines.append(f"  (define {warm_var} (source:compile (fixture:files {prev_cache} [{m}]) {prev_cache} {m}))")
        # 2. Remove ONLY this target module so its dependencies stay cached while target compiles fresh.
        lines.append(f"  (define {dep_var} (DeepSeq (_1 {warm_var}) (driver:remove-foil-cache {m} (_0 {warm_var}))))")
        # 3. Measure target module cleanly (warmup=0 since warm_var already warmed laws/caches, or user warmup).
        extra_warm = max(0, warmup - 1)
        lines.append(f"  (bench-one {cid} {m} {dep_var} {extra_warm} {iterations})")
        lines.append(f"  (define {next_cache} (_0 {warm_var}))")
        prev_cache = next_cache
    lines.append("  1)")
    lines.append('(Seq (run-corpus 0) (print "PERF-BATCH-DONE"))')

    script = "\n".join(lines) + "\n"
    log, wall_secs = _run_wisp_script(wisp, snap_dir, staged_src, script, None, timeout=timeout)
    parsed = parse_perf_log(log)

    by_case: dict[str, list[SampleRecord]] = {}
    for rec in parsed:
        by_case.setdefault(rec.case_id, []).append(rec)

    modules: list[dict[str, Any]] = []
    for spec in specs:
        recs = by_case.get(spec.name, [])
        if len(recs) != iterations:
            raise RuntimeError(
                f"Expected {iterations} samples for {spec.name}, got {len(recs)}"
            )
        agg = _aggregate_samples(recs)
        foil_path = ROOT / "src" / "foil" / f"{spec.module}.foil"
        src_lines = foil_path.read_text().count("\n") if foil_path.is_file() else 0
        modules.append({
            "name": spec.name,
            "description": spec.description,
            "tier": spec.tier,
            "source_lines": src_lines,
            **agg,
        })

    return {
        "name": "corpus",
        "kind": "corpus",
        "description": "Real repository Foil modules (dependencies pre-cached; exclusive per-module cost)",
        "wall_seconds": round(wall_secs, 3),
        "modules": modules,
    }


def measure_instrumentation_overhead(
    wisp: str,
    inst_snap: Path,
    inst_src: Path,
    *,
    iterations: int = 3,
    timeout: float = 900,
) -> dict[str, Any]:
    """Compare wall-clock compile time on uninstrumented vs instrumented snapshots."""
    raw_snap, raw_src = ensure_staged(wisp, instrumented=False, timeout=timeout)

    cases: list[tuple[str, str, str | None]] = [
        ("scale_monomorphic:100", "perf_bench/overhead_mono_100", SCALING_BY_NAME["scale_monomorphic"].generator(100)),
        ("poly_instantiations:30", "perf_bench/overhead_poly_30", SCALING_BY_NAME["poly_instantiations"].generator(30)),
        ("corpus_bst", "test_fixtures/bst", None),
    ]
    extra_files = {mod: txt for _, mod, txt in cases if txt is not None}

    def build_raw_timer_script() -> str:
        lines = [
            "(#bind std (#module std))",
            "(#import std)",
            "(#bind reef (#module reef))",
            "(#import reef)",
            "(#bind driver (#module foil-new-env))",
            "(#bind source (#module foil-source))",
            "(#bind fixture (#module foil-test-context))",
            "(define (time-raw cid mod iters)",
            "  (define ctx (fixture:files driver:empty-foil-cache [mod]))",
            "  (define w (source:compile ctx driver:empty-foil-cache mod))",
            "  (define (go i)",
            "    (If (Ge i iters) 0",
            "      (let* ((t0 (Now 0))",
            "             (r (Seq t0 (source:compile ctx driver:empty-foil-cache mod)))",
            "             (t1 (DeepSeq (_1 r) (Now 0)))",
            '             (_p (print ("PERF-RAW" cid (Div (Sub t1 t0) 1000)))))',
            "        (Seq _p (go (Inc i))))))",
            "  (DeepSeq (_1 w) (go 0)))",
            "(define (run z)",
        ]
        for cid, mod, _ in cases:
            lines.append(f"  (time-raw {_rvr_str(cid)} {_rvr_str(mod)} {iterations})")
        lines.append("  1)")
        lines.append('(Seq (run 0) (print "PERF-BATCH-DONE"))')
        return "\n".join(lines) + "\n"

    script = build_raw_timer_script()
    raw_log, _ = _run_wisp_script(wisp, raw_snap, raw_src, script, extra_files, timeout=timeout)
    inst_log, _ = _run_wisp_script(wisp, inst_snap, inst_src, script, extra_files, timeout=timeout)

    def extract_raw(log: str) -> dict[str, list[int]]:
        out: dict[str, list[int]] = {}
        for m in _RE_RAW.finditer(log):
            cid = tr.decode_atom(m[1])
            out.setdefault(cid, []).append(decode_nat(m[2]))
        return out

    raw_times = extract_raw(raw_log)
    inst_times = extract_raw(inst_log)
    comparisons: list[dict[str, Any]] = []
    for cid, _, _ in cases:
        rmed = int(round(statistics.median(raw_times[cid])))
        imed = int(round(statistics.median(inst_times[cid])))
        delta_pct = round(100.0 * (imed - rmed) / rmed, 2) if rmed > 0 else 0.0
        comparisons.append({
            "case": cid,
            "uninstrumented_us": rmed,
            "instrumented_us": imed,
            "overhead_us": imed - rmed,
            "overhead_pct": delta_pct,
        })
    return {"cases": comparisons}

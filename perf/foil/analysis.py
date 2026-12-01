"""Scaling-curve analysis, regression comparison, and Markdown/CSV reporting."""
from __future__ import annotations

import csv
import io
import math
from typing import Any

from runner import COARSE_BUCKETS, ELAB_SUBPHASES, LOWER_SUBPHASES, TOP_LEVEL_PHASES


def fit_power_law(xs: list[float], ys: list[float]) -> dict[str, float | str] | None:
    """Fit log(y) = a + alpha * log(x) by OLS for positive (x, y) pairs."""
    pairs = [(x, y) for x, y in zip(xs, ys) if x > 0 and y > 0]
    if len(pairs) < 2:
        return None
    lx = [math.log(x) for x, _ in pairs]
    ly = [math.log(y) for _, y in pairs]
    mx = sum(lx) / len(lx)
    my = sum(ly) / len(ly)
    sxx = sum((x - mx) ** 2 for x in lx)
    if sxx == 0:
        return None
    sxy = sum((x - mx) * (y - my) for x, y in zip(lx, ly))
    alpha = sxy / sxx
    intercept = my - alpha * mx
    ss_tot = sum((y - my) ** 2 for y in ly)
    ss_res = sum((y - (intercept + alpha * x)) ** 2 for x, y in zip(lx, ly))
    r2 = 1.0 - (ss_res / ss_tot) if ss_tot > 0 else 1.0
    return {
        "exponent": round(alpha, 3),
        "r2": round(r2, 4),
        "coeff": round(math.exp(intercept), 3),
        "classification": classify_power(alpha),
    }


def fit_exponential(xs: list[float], ys: list[float]) -> dict[str, float] | None:
    """Fit log(y) = a + b * x => y ~ c * base^x by OLS for positive y."""
    pairs = [(x, y) for x, y in zip(xs, ys) if y > 0]
    if len(pairs) < 3:
        return None
    xvals = [x for x, _ in pairs]
    ly = [math.log(y) for _, y in pairs]
    mx = sum(xvals) / len(xvals)
    my = sum(ly) / len(ly)
    sxx = sum((x - mx) ** 2 for x in xvals)
    if sxx == 0:
        return None
    sxy = sum((x - mx) * (y - my) for x, y in zip(xvals, ly))
    slope = sxy / sxx
    intercept = my - slope * mx
    ss_tot = sum((y - my) ** 2 for y in ly)
    ss_res = sum((y - (intercept + slope * x)) ** 2 for x, y in zip(xvals, ly))
    r2 = 1.0 - (ss_res / ss_tot) if ss_tot > 0 else 1.0
    base = math.exp(slope)
    return {
        "base": round(base, 3),
        "r2": round(r2, 4),
    }


def classify_power(alpha: float) -> str:
    if alpha < 0.25:
        return "~O(1)"
    if alpha < 0.80:
        return "sublinear"
    if alpha < 1.25:
        return "~O(N)"
    if alpha < 1.65:
        return "superlinear (~O(N log N) .. N^1.5)"
    if alpha < 2.35:
        return "~O(N^2)"
    return f"~O(N^{alpha:.1f})"


def analyze_scaling_suite(suite: dict[str, Any]) -> dict[str, Any]:
    """Compute growth exponents, exponential checks, dominant phase, and per-unit costs."""
    points = suite["points"]
    if suite["name"] == "feature_import_surface":
        # Use visible_marks as the meaningful x-axis for import-surface scaling!
        xs = [float(p["counters"].get("visible_marks", 0)) for p in points]
        x_label = "visible_marks"
    else:
        xs = [float(p["param"]) for p in points]
        x_label = suite["param_name"]

    ys_total = [float(p["total_us"]["median"]) for p in points]
    power_total = fit_power_law(xs, ys_total)
    exp_total = fit_exponential(xs, ys_total)

    # Decide whether exponential fits meaningfully better than power-law (for depth benchmarks).
    growth_label = power_total["classification"] if power_total else "n/a"
    if (
        exp_total
        and power_total
        and exp_total["base"] >= 1.35
        and exp_total["r2"] > 0.96
        and exp_total["r2"] > power_total["r2"] + 0.01
    ):
        growth_label = f"EXPONENTIAL (~{exp_total['base']:.2f}^N, R²={exp_total['r2']:.3f})"
    else:
        # Check if phase.elaborate itself is cleanly exponential even when small-N fixed overhead masks Total.
        ys_elab = [float(p["buckets"]["elaborate"]["median_us"]) for p in points]
        exp_elab = fit_exponential(xs, ys_elab)
        pow_elab = fit_power_law(xs, ys_elab)
        if (
            exp_elab
            and pow_elab
            and max(ys_elab, default=0) >= 5000
            and exp_elab["base"] >= 1.45
            and exp_elab["r2"] > 0.98
            and exp_elab["r2"] > pow_elab["r2"] + 0.01
        ):
            growth_label = (
                f"EXPONENTIAL in elab (~{exp_elab['base']:.2f}^N, R²={exp_elab['r2']:.3f})"
            )

    phase_fits: dict[str, dict[str, Any]] = {}
    for bucket in COARSE_BUCKETS:
        b_ys = [float(p["buckets"][bucket]["median_us"]) for p in points]
        fit = fit_power_law(xs, b_ys)
        if fit:
            phase_fits[bucket] = fit

    # Also fit the hottest fine-grained subphases (elab.e-elab-decls, elab.e-wf, lower.l-ir, lower.l-codegen, etc.)
    hot_subphases = (
        "parse.rex",
        "parse.sast",
        "head.build",
        "elab.init",
        "elab.e-refine-types",
        "elab.e-derive-sums",
        "elab.e-elab-decls",
        "elab.e-wf",
        "elab.e-extend",
        "phase.materialize",
        "lower.l-keys",
        "lower.l-ir",
        "lower.l-codegen",
    )
    subphase_fits: dict[str, dict[str, Any]] = {}
    for ph in hot_subphases:
        p_ys = [float(p["phases"].get(ph, {}).get("median_us", 0)) for p in points]
        if max(p_ys, default=0) >= 500:  # ignore noise < 0.5 ms
            fit = fit_power_law(xs, p_ys)
            if fit:
                subphase_fits[ph] = {
                    **fit,
                    "max_ms": round(max(p_ys) / 1000.0, 2),
                }

    # Dominant bucket at smallest and largest size
    first_dom = max(points[0]["buckets"].items(), key=lambda kv: kv[1]["median_us"])
    last_dom = max(points[-1]["buckets"].items(), key=lambda kv: kv[1]["median_us"])

    # Per-unit marginal cost between smallest and largest points
    last_x = xs[-1] if xs else 0
    us_per_unit = round(ys_total[-1] / last_x, 1) if last_x > 0 else 0.0
    dx = (xs[-1] - xs[0]) if len(xs) >= 2 else 0.0
    marginal_us_per_unit = round((ys_total[-1] - ys_total[0]) / dx, 1) if dx > 0 else 0.0

    # Upper-half power-law fit (reduces fixed ~25ms module-overhead floor bias)
    upper_power = fit_power_law(xs[len(xs) // 2 :], ys_total[len(ys_total) // 2 :]) if len(xs) >= 4 else power_total

    # Identify hottest superlinear sub-phase (alpha >= 1.30 and max >= 2ms)
    superlinear_sub = None
    candidates = [
        (k, v)
        for k, v in subphase_fits.items()
        if v["exponent"] >= 1.30 and v["max_ms"] >= 2.0 and v["r2"] >= 0.85
    ]
    if candidates:
        k, v = max(candidates, key=lambda kv: (kv[1]["exponent"], kv[1]["max_ms"]))
        superlinear_sub = {"phase": k, "exponent": v["exponent"], "max_ms": v["max_ms"], "r2": v["r2"]}

    return {
        "x_axis": x_label,
        "growth_summary": growth_label,
        "power_law": power_total,
        "upper_power_law": upper_power,
        "exponential": exp_total,
        "bucket_fits": phase_fits,
        "subphase_fits": subphase_fits,
        "superlinear_hotspot": superlinear_sub,
        "dominant_smallest": {"bucket": first_dom[0], "pct": first_dom[1]["pct"]},
        "dominant_largest": {"bucket": last_dom[0], "pct": last_dom[1]["pct"]},
        "us_per_unit_at_max": us_per_unit,
        "marginal_us_per_unit": marginal_us_per_unit,
    }


def enrich_report(data: dict[str, Any]) -> dict[str, Any]:
    """Attach scaling analysis to every scaling suite in a result payload."""
    for suite in data.get("scaling", []):
        suite["analysis"] = analyze_scaling_suite(suite)
    return data


def fmt_ms(us: float | int) -> str:
    ms = us / 1000.0
    if ms >= 1000:
        return f"{ms:,.1f}"
    if ms >= 10:
        return f"{ms:.1f}"
    return f"{ms:.2f}"


def render_markdown(data: dict[str, Any]) -> str:
    """Render a comprehensive Markdown report from a benchmark run payload."""
    meta = data.get("metadata", {})
    lines: list[str] = [
        "# Foil Compiler Performance Metrics Report",
        "",
        f"- **Revision:** `{meta.get('git_rev', 'unknown')}` (dirty: `{meta.get('git_dirty', False)}`)",
        f"- **Timestamp (UTC):** `{meta.get('timestamp_utc', '')}`",
        f"- **Runtime:** `{meta.get('wisp', '')}`",
        f"- **Platform:** `{meta.get('platform', '')}` (`{meta.get('cpu_count', '?')}` CPUs)",
        f"- **Mode:** iterations={meta.get('iterations')}, warmup={meta.get('warmup')}, quick={meta.get('quick')}",
        "",
    ]

    # Overhead check if present
    overhead = data.get("overhead")
    if overhead and overhead.get("cases"):
        lines.extend([
            "## Instrumentation Overhead Verification",
            "",
            "| Benchmark | Uninstrumented (ms) | Instrumented (ms) | Delta (ms) | Overhead |",
            "| --- | ---: | ---: | ---: | ---: |",
        ])
        for c in overhead["cases"]:
            lines.append(
                f"| `{c['case']}` | {fmt_ms(c['uninstrumented_us'])} | "
                f"{fmt_ms(c['instrumented_us'])} | {fmt_ms(c['overhead_us'])} | "
                f"{c['overhead_pct']:+.2f}% |"
            )
        lines.append("")

    # Executive scaling summary table
    scaling = data.get("scaling", [])
    if scaling:
        lines.extend([
            "## Scaling Overview (How Compile Time Grows by Feature)",
            "",
            "| Benchmark | Category | Axis | Range | Max Total (ms) | Marginal (ms/unit) | Upper α | Growth / Superlinear Hotspot | Dominant Phase |",
            "| --- | --- | --- | --- | ---: | ---: | ---: | --- | --- |",
        ])
        for s in scaling:
            an = s.get("analysis") or analyze_scaling_suite(s)
            pts = s["points"]
            p0, p1 = pts[0], pts[-1]
            rng = (
                f"{p0.get('tier_label', p0['param'])} → {p1.get('tier_label', p1['param'])}"
                if s["name"] == "feature_import_surface"
                else f"{p0['param']} → {p1['param']}"
            )
            upl = an.get("upper_power_law") or an.get("power_law")
            alpha_str = f"{upl['exponent']:.2f}" if upl else "n/a"
            hotspot = an.get("superlinear_hotspot")
            if "EXPONENTIAL" in an["growth_summary"]:
                growth_col = an["growth_summary"]
            elif hotspot:
                growth_col = f"{an['growth_summary']}; `{hotspot['phase']}` α={hotspot['exponent']:.2f}"
            else:
                growth_col = an["growth_summary"]
            dom = an["dominant_largest"]
            marg_ms = an.get("marginal_us_per_unit", 0.0) / 1000.0
            lines.append(
                f"| `{s['name']}` | {s['category']} | {an['x_axis']} | {rng} | "
                f"{fmt_ms(p1['total_us']['median'])} | {marg_ms:.2f} | "
                f"{alpha_str} | {growth_col} | `{dom['bucket']}` ({dom['pct']:.1f}%) |"
            )
        lines.append("")

        # Paired comparisons (inferred vs explicit, legacy vs next)
        by_name = {s["name"]: s for s in scaling}
        if "poly_infer_flat" in by_name and "poly_explicit_flat" in by_name:
            lines.extend(["### Polymorphic Inference Overhead (Flat Calls)", ""])
            lines.extend([
                "| Calls | Explicit (ms) | Inferred (ms) | Ratio | Elab Explicit (ms) | Elab Inferred (ms) |",
                "| ---: | ---: | ---: | ---: | ---: | ---: |",
            ])
            exp_pts = {p["param"]: p for p in by_name["poly_explicit_flat"]["points"]}
            for p in by_name["poly_infer_flat"]["points"]:
                ep = exp_pts.get(p["param"])
                if not ep:
                    continue
                ratio = p["total_us"]["median"] / max(1, ep["total_us"]["median"])
                lines.append(
                    f"| {p['param']} | {fmt_ms(ep['total_us']['median'])} | "
                    f"{fmt_ms(p['total_us']['median'])} | {ratio:.2f}x | "
                    f"{fmt_ms(ep['buckets']['elaborate']['median_us'])} | "
                    f"{fmt_ms(p['buckets']['elaborate']['median_us'])} |"
                )
            lines.append("")

        if "poly_infer_nested" in by_name and "poly_explicit_nested" in by_name:
            lines.extend(["### Polymorphic Inference Overhead (Nested Calls — Exponential Check)", ""])
            lines.extend([
                "| Depth | Explicit (ms) | Inferred (ms) | Ratio | Inferred Elab-Decls (ms) | Step Ratio (T_d / T_{d-2}) |",
                "| ---: | ---: | ---: | ---: | ---: | ---: |",
            ])
            exp_pts = {p["param"]: p for p in by_name["poly_explicit_nested"]["points"]}
            prev_inf = None
            for p in by_name["poly_infer_nested"]["points"]:
                ep = exp_pts.get(p["param"])
                if not ep:
                    continue
                inf_tot = p["total_us"]["median"]
                ratio = inf_tot / max(1, ep["total_us"]["median"])
                elab_d = p["phases"].get("elab.e-elab-decls", {}).get("median_us", 0)
                step_str = f"{inf_tot / prev_inf:.2f}x" if prev_inf and prev_inf > 0 else "—"
                prev_inf = inf_tot
                lines.append(
                    f"| {p['param']} | {fmt_ms(ep['total_us']['median'])} | "
                    f"{fmt_ms(inf_tot)} | {ratio:.2f}x | {fmt_ms(elab_d)} | {step_str} |"
                )
            lines.append("")

        if "feature_import_surface" in by_name:
            lines.extend(["### Import Surface Breakdown (Artifact Reload vs Head/World Scaling)", ""])
            lines.extend([
                "| Tier | Visible Marks | TypeWorld NS | `head.builtins` (ms) | `imports.resolve` (ms) | `head.build` (ms) | `elab.init` (ms) | Total (ms) |",
                "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
            ])
            for p in by_name["feature_import_surface"]["points"]:
                ph = p["phases"]
                c = p["counters"]
                lines.append(
                    f"| `{p.get('tier_label', p['param'])}` | {c.get('visible_marks', 0)} | "
                    f"{c.get('type_world_ns', 0)} | "
                    f"{fmt_ms(ph.get('head.builtins', {}).get('median_us', 0))} | "
                    f"{fmt_ms(ph.get('imports.resolve', {}).get('median_us', 0))} | "
                    f"{fmt_ms(ph.get('head.build', {}).get('median_us', 0))} | "
                    f"{fmt_ms(ph.get('elab.init', {}).get('median_us', 0))} | "
                    f"**{fmt_ms(p['total_us']['median'])}** |"
                )
            lines.append("")

        if "feature_syntax_legacy" in by_name and "feature_syntax_next" in by_name:
            lines.extend(["### Syntax Frontend Comparison (Standard Rex vs Foil 1.0 `~~ next`)", ""])
            lines.extend([
                "| Decls | Legacy Total (ms) | `~~ next` Total (ms) | Legacy Rex+SAST (ms) | `~~ next` Rex+SAST (ms) | Parse Ratio |",
                "| ---: | ---: | ---: | ---: | ---: | ---: |",
            ])
            leg_pts = {p["param"]: p for p in by_name["feature_syntax_legacy"]["points"]}
            for p in by_name["feature_syntax_next"]["points"]:
                lp = leg_pts.get(p["param"])
                if not lp:
                    continue
                l_parse = lp["buckets"]["parse"]["median_us"]
                n_parse = p["buckets"]["parse"]["median_us"]
                ratio = n_parse / max(1, l_parse)
                lines.append(
                    f"| {p['param']} | {fmt_ms(lp['total_us']['median'])} | "
                    f"{fmt_ms(p['total_us']['median'])} | {fmt_ms(l_parse)} | "
                    f"{fmt_ms(n_parse)} | {ratio:.2f}x |"
                )
            lines.append("")

    # Corpus breakdown
    corpus = data.get("corpus")
    if corpus and corpus.get("modules"):
        lines.extend([
            "## Real Corpus Module Phase Breakdown (Exclusive, Dependencies Pre-Cached)",
            "",
            "| Module | LOC | Decls | Own Keys | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Unacct |",
            "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
        ])
        for m in corpus["modules"]:
            c = m["counters"]
            b = m["buckets"]
            acc = m["accounting"]
            lines.append(
                f"| `{m['module']}` | {m['source_lines']} | {c.get('sast_decls', 0)} | "
                f"{c.get('own_keys', 0)} | **{fmt_ms(m['total_us']['median'])}** | "
                f"{fmt_ms(b['parse']['median_us'])} ({b['parse']['pct']:.0f}%) | "
                f"{fmt_ms(b['imports_head']['median_us'])} ({b['imports_head']['pct']:.0f}%) | "
                f"{fmt_ms(b['elaborate']['median_us'])} ({b['elaborate']['pct']:.0f}%) | "
                f"{fmt_ms(b['materialize']['median_us'])} ({b['materialize']['pct']:.0f}%) | "
                f"{fmt_ms(b['lower']['median_us'])} ({b['lower']['pct']:.0f}%) | "
                f"{fmt_ms(b['finalize']['median_us'])} ({b['finalize']['pct']:.0f}%) | "
                f"{acc['unaccounted_pct']:+.1f}% |"
            )
        lines.append("")

        # Corpus fine-grained subphase breakdown (elaboration & lowering)
        lines.extend([
            "### Corpus Fine-Grained Elaboration & Lowering Sub-Phases (ms)",
            "",
            "| Module | rex | sast | head | e-init | refine | derive | elab-decls | wf | extend | mc-walk | l-keys | l-ir | l-cgen | overlays | sub-cache |",
            "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
        ])
        for m in corpus["modules"]:
            ph = m["phases"]
            c = m["counters"]
            def g(k: str) -> str:
                return fmt_ms(ph.get(k, {}).get("median_us", 0))
            lines.append(
                f"| `{m['module']}` | {g('parse.rex')} | {g('parse.sast')} | {g('head.build')} | "
                f"{g('elab.init')} | {g('elab.e-refine-types')} | {g('elab.e-derive-sums')} | "
                f"{g('elab.e-elab-decls')} | {g('elab.e-wf')} | {g('elab.e-extend')} | "
                f"{g('phase.materialize')} | {g('lower.l-keys')} | {g('lower.l-ir')} | "
                f"{g('lower.l-codegen')} | {c.get('type_world_overlays', 0)} | {c.get('subtype_cache_entries', 0)} |"
            )
        lines.append("")

    # Detailed per-suite tables
    if scaling:
        lines.extend(["## Detailed Scaling Suite Breakdowns", ""])
        for s in scaling:
            an = s.get("analysis") or analyze_scaling_suite(s)
            lines.extend([
                f"### `{s['name']}` — {s['description']}",
                "",
                f"- **Growth:** {an['growth_summary']} (axis: `{an['x_axis']}`)",
            ])
            if an.get("subphase_fits"):
                hot = sorted(
                    an["subphase_fits"].items(),
                    key=lambda kv: kv[1]["max_ms"],
                    reverse=True,
                )[:5]
                hot_str = ", ".join(
                    f"`{k}`: α={v['exponent']:.2f} (max {v['max_ms']:.1f}ms)"
                    for k, v in hot
                )
                lines.append(f"- **Top sub-phase scaling:** {hot_str}")
            lines.extend([
                "",
                f"| {s['param_name']} | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |",
                "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
            ])
            for p in s["points"]:
                b = p["buckets"]
                c = p["counters"]
                lbl = p.get("tier_label", str(p["param"]))
                lines.append(
                    f"| {lbl} | **{fmt_ms(p['total_us']['median'])}** | "
                    f"{fmt_ms(b['parse']['median_us'])} | {fmt_ms(b['imports_head']['median_us'])} | "
                    f"{fmt_ms(b['elaborate']['median_us'])} | {fmt_ms(b['materialize']['median_us'])} | "
                    f"{fmt_ms(b['lower']['median_us'])} | {fmt_ms(b['finalize']['median_us'])} | "
                    f"{c.get('sast_decls', 0)} | {c.get('own_keys', 0)} | "
                    f"{c.get('type_world_overlays', 0)} | {c.get('subtype_cache_entries', 0)} | "
                    f"{c.get('materialized_consts', 0)} |"
                )
            lines.append("")

    return "\n".join(lines) + "\n"


def render_csv(data: dict[str, Any]) -> str:
    """Flatten all scaling points and corpus modules into one tidy CSV table."""
    buf = io.StringIO()
    cols = [
        "suite",
        "kind",
        "category",
        "param",
        "module",
        "source_lines",
        "total_us",
        "pure_compile_us",
        *TOP_LEVEL_PHASES,
        *ELAB_SUBPHASES,
        *LOWER_SUBPHASES,
        "sast_decls",
        "own_keys",
        "lowerable_keys",
        "visible_marks",
        "type_world_ns",
        "type_world_overlays",
        "unfold_cache_entries",
        "subtype_cache_entries",
        "materialized_consts",
    ]
    w = csv.DictWriter(buf, fieldnames=cols)
    w.writeheader()

    def write_entry(suite_name: str, kind: str, cat: str, param: Any, entry: dict[str, Any]) -> None:
        ph = entry["phases"]
        c = entry["counters"]
        row: dict[str, Any] = {
            "suite": suite_name,
            "kind": kind,
            "category": cat,
            "param": param,
            "module": entry["module"],
            "source_lines": entry.get("source_lines", 0),
            "total_us": entry["total_us"]["median"],
            "pure_compile_us": entry["pure_compile_us"]["median"],
        }
        for k in (*TOP_LEVEL_PHASES, *ELAB_SUBPHASES, *LOWER_SUBPHASES):
            row[k] = ph.get(k, {}).get("median_us", 0)
        for k in (
            "sast_decls",
            "own_keys",
            "lowerable_keys",
            "visible_marks",
            "type_world_ns",
            "type_world_overlays",
            "unfold_cache_entries",
            "subtype_cache_entries",
            "materialized_consts",
        ):
            row[k] = c.get(k, 0)
        w.writerow(row)

    for s in data.get("scaling", []):
        for p in s["points"]:
            write_entry(s["name"], "scaling", s["category"], p["param"], p)
    corpus = data.get("corpus")
    if corpus:
        for m in corpus.get("modules", []):
            write_entry(m["name"], "corpus", "corpus", m["module"], m)
    return buf.getvalue()


def compare_runs(
    baseline: dict[str, Any],
    current: dict[str, Any],
    *,
    threshold_pct: float = 10.0,
) -> dict[str, Any]:
    """Compare two benchmark result payloads and flag regressions exceeding threshold_pct."""
    def index_entries(payload: dict[str, Any]) -> dict[str, dict[str, Any]]:
        idx: dict[str, dict[str, Any]] = {}
        for s in payload.get("scaling", []):
            for p in s["points"]:
                idx[f"{s['name']}:{p['param']}"] = p
        corpus = payload.get("corpus")
        if corpus:
            for m in corpus.get("modules", []):
                idx[m["name"]] = m
        return idx

    b_idx = index_entries(baseline)
    c_idx = index_entries(current)
    rows: list[dict[str, Any]] = []
    regressions: list[dict[str, Any]] = []
    improvements: list[dict[str, Any]] = []

    for key in sorted(b_idx.keys() & c_idx.keys()):
        b = b_idx[key]
        c = c_idx[key]
        b_us = b["total_us"]["median"]
        c_us = c["total_us"]["median"]
        delta_us = c_us - b_us
        delta_pct = round(100.0 * delta_us / b_us, 2) if b_us > 0 else 0.0
        # Identify which top-level phase contributed the largest absolute shift.
        phase_deltas = {
            ph: c["phases"].get(ph, {}).get("median_us", 0)
            - b["phases"].get(ph, {}).get("median_us", 0)
            for ph in TOP_LEVEL_PHASES
        }
        top_mover = max(phase_deltas.items(), key=lambda kv: abs(kv[1]))
        status = "ok"
        if delta_pct >= threshold_pct and abs(delta_us) >= 1000:
            status = "regression"
        elif delta_pct <= -threshold_pct and abs(delta_us) >= 1000:
            status = "improvement"
        row = {
            "key": key,
            "baseline_us": b_us,
            "current_us": c_us,
            "delta_us": delta_us,
            "delta_pct": delta_pct,
            "top_mover_phase": top_mover[0],
            "top_mover_us": top_mover[1],
            "status": status,
        }
        rows.append(row)
        if status == "regression":
            regressions.append(row)
        elif status == "improvement":
            improvements.append(row)

    return {
        "threshold_pct": threshold_pct,
        "compared": len(rows),
        "regressions": regressions,
        "improvements": improvements,
        "rows": rows,
    }


def render_comparison_markdown(diff: dict[str, Any]) -> str:
    lines = [
        "# Foil Compiler Performance Comparison",
        "",
        f"- **Compared cases:** {diff['compared']}",
        f"- **Threshold:** ±{diff['threshold_pct']:.1f}% (min ±1.0 ms)",
        f"- **Regressions:** {len(diff['regressions'])}",
        f"- **Improvements:** {len(diff['improvements'])}",
        "",
        "| Case | Baseline (ms) | Current (ms) | Delta (ms) | Delta % | Top Mover | Status |",
        "| --- | ---: | ---: | ---: | ---: | --- | --- |",
    ]
    for r in diff["rows"]:
        lines.append(
            f"| `{r['key']}` | {fmt_ms(r['baseline_us'])} | {fmt_ms(r['current_us'])} | "
            f"{fmt_ms(r['delta_us'])} | {r['delta_pct']:+.1f}% | "
            f"`{r['top_mover_phase']}` ({fmt_ms(r['top_mover_us'])}ms) | {r['status']} |"
        )
    return "\n".join(lines) + "\n"

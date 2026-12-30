#!/usr/bin/env python3
"""Generate crisp SVG -> Retina PNG diagnostic charts from diag_bench.py results.json."""
from __future__ import annotations

import json
import math
import subprocess
import sys
from pathlib import Path
from typing import Any


def esc(s: str) -> str:
    return s.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')


def render_svg_to_png(svg_text: str, out_png: Path) -> None:
    svg_path = out_png.with_suffix('.svg')
    svg_path.write_text(svg_text)
    subprocess.run(
        ['rsvg-convert', '-z', '2', '-o', str(out_png), str(svg_path)],
        check=True,
    )


def svg_header(w: int, h: int, title: str, subtitle: str = '') -> list[str]:
    out = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">',
        '<style>',
        '  text { font-family: -apple-system, BlinkMacSystemFont, "SF Pro Text", Helvetica, Arial, sans-serif; fill: #1e293b; }',
        '  .title { font-size: 16px; font-weight: 700; }',
        '  .sub { font-size: 11px; fill: #64748b; }',
        '  .axis { font-size: 10px; fill: #475569; }',
        '  .val { font-size: 9.5px; font-weight: 600; fill: #0f172a; }',
        '  .leg { font-size: 10px; fill: #334155; }',
        '  .grid { stroke: #e2e8f0; stroke-width: 1; }',
        '  .budget120 { stroke: #ef4444; stroke-width: 1.5; stroke-dasharray: 5,3; }',
        '  .budget60 { stroke: #f59e0b; stroke-width: 1.5; stroke-dasharray: 3,3; }',
        '</style>',
        f'<rect width="{w}" height="{h}" fill="#ffffff" rx="6"/>',
        f'<text x="24" y="28" class="title">{esc(title)}</text>',
    ]
    if subtitle:
        out.append(f'<text x="24" y="45" class="sub">{esc(subtitle)}</text>')
    return out


def chart_modes(res: dict[str, Any], out_png: Path) -> None:
    modes = res.get('modes', {})
    w, h = 860, 360
    s = svg_header(w, h, 'Execution Modes A–E: Instrumentation & Automation Contamination',
                   '1.25s continuous 120 Hz Left Panel divider drag (Apple M5 Pro, 120 Hz ProMotion)')

    # Left panel: Wall time & CPU time (C0, C1, C2, D)
    items = []
    for key, lbl, col in [
        ('C0_uninstrumented', 'C0 Uninstrumented', '#64748b'),
        ('C1_level1_trace', 'C1 Level-1 Trace', '#3b82f6'),
        ('C2_level2_trace', 'C2 Level-2 Trace', '#2563eb'),
        ('D_replay_with_capture', 'D + GPU Readback', '#ef4444'),
    ]:
        if key in modes:
            m = modes[key]
            a = m.get('analysis', {})
            p50 = a.get('frame_cpu_dur_ms', {}).get('p50', 0.0)
            p95 = a.get('frame_cpu_dur_ms', {}).get('p95', 0.0)
            items.append((lbl, m.get('wall_s', 0.0), m.get('cpu_s', 0.0), p50, p95, col))

    # Plot 1: Wall & CPU seconds
    px0, py0, pw, ph = 55, 78, 340, 220
    max_s = max((max(x[1], x[2]) for x in items), default=1.0) * 1.2
    s.append(f'<text x="{px0}" y="{py0 - 10}" class="axis" font-weight="600">Total Wall vs CPU Time (s)</text>')
    for i in range(5):
        v = max_s * i / 4.0
        y = py0 + ph - ph * i / 4.0
        s.append(f'<line x1="{px0}" y1="{y:.1f}" x2="{px0+pw}" y2="{y:.1f}" class="grid"/>')
        s.append(f'<text x="{px0-6}" y="{y+3:.1f}" text-anchor="end" class="axis">{v:.1f}s</text>')

    bw = pw / max(1, len(items))
    for i, (lbl, wall, cpu, _, _, col) in enumerate(items):
        gx = px0 + i * bw + 14
        hw = (bw - 34) / 2
        yh_w = ph * wall / max_s
        yh_c = ph * cpu / max_s
        s.append(f'<rect x="{gx:.1f}" y="{py0+ph-yh_w:.1f}" width="{hw:.1f}" height="{yh_w:.1f}" fill="{col}" rx="2"/>')
        s.append(f'<rect x="{gx+hw+4:.1f}" y="{py0+ph-yh_c:.1f}" width="{hw:.1f}" height="{yh_c:.1f}" fill="{col}" opacity="0.45" rx="2"/>')
        s.append(f'<text x="{gx+hw/2:.1f}" y="{py0+ph-yh_w-4:.1f}" text-anchor="middle" class="val">{wall:.2f}s</text>')
        s.append(f'<text x="{gx+hw+4+hw/2:.1f}" y="{py0+ph-yh_c-4:.1f}" text-anchor="middle" class="axis">{cpu:.2f}s</text>')
        s.append(f'<text x="{gx+hw+2:.1f}" y="{py0+ph+16}" text-anchor="middle" class="axis">{esc(lbl.split()[0])}</text>')
        s.append(f'<text x="{gx+hw+2:.1f}" y="{py0+ph+28}" text-anchor="middle" class="sub">{" ".join(lbl.split()[1:])}</text>')

    # Plot 2: Per-frame duration (ms) for C1, C2, D, E
    qx0, qy0, qw, qh = 465, 78, 365, 220
    e_info = modes.get('E_automation_harness', {})
    e_lines = [l for l in (e_info.get('output') or []) if 'step_ev_us=' in l]
    e_line = e_lines[-1] if e_lines else ''
    def parse_kv(line: str, k: str) -> float:
        for tok in line.split():
            if tok.startswith(k + '='):
                return float(tok.split('=')[1].strip('",)]'))
        return 0.0
    e_step_ms = (parse_kv(e_line, 'step_ev_us') + parse_kv(e_line, 'step_lay_us') +
                 parse_kv(e_line, 'step_drw_us') + parse_kv(e_line, 'step_gpu_readback_us')) / 1000.0
    e_cold_ms = parse_kv(e_line, 'full_render_offscreen_cold_us') / 1000.0
    e_png_ms = e_info.get('png_zlib_1280x800_ms', 0.0)
    e_total_ms = e_step_ms + e_png_ms
    e_cold_tot = e_cold_ms + e_png_ms

    f_items = [
        ('C1 L1 Trace', items[1][3] if len(items) > 1 else 0.0, items[1][4] if len(items) > 1 else 0.0, '#3b82f6'),
        ('C2 L2 Trace', items[2][3] if len(items) > 2 else 0.0, items[2][4] if len(items) > 2 else 0.0, '#2563eb'),
        ('D + Readback', items[3][3] if len(items) > 3 else 0.0, items[3][4] if len(items) > 3 else 0.0, '#ef4444'),
        ('E Harness+PNG', e_total_ms, max(e_total_ms, e_cold_tot), '#dc2626'),
    ]
    max_ms = max((max(x[1], x[2]) for x in f_items), default=20.0) * 1.2
    s.append(f'<text x="{qx0}" y="{qy0 - 10}" class="axis" font-weight="600">Per-Frame Cost: p50 (solid) &amp; p95/cold (tinted) ms</text>')
    for i in range(5):
        v = max_ms * i / 4.0
        y = qy0 + qh - qh * i / 4.0
        s.append(f'<line x1="{qx0}" y1="{y:.1f}" x2="{qx0+qw}" y2="{y:.1f}" class="grid"/>')
        s.append(f'<text x="{qx0-6}" y="{y+3:.1f}" text-anchor="end" class="axis">{v:.0f}</text>')
    y120 = qy0 + qh - qh * 8.33 / max_ms
    s.append(f'<line x1="{qx0}" y1="{y120:.1f}" x2="{qx0+qw}" y2="{y120:.1f}" class="budget120"/>')
    s.append(f'<text x="{qx0+2}" y="{y120-4:.1f}" text-anchor="start" class="axis" fill="#ef4444">8.33ms (120Hz)</text>')

    bw2 = qw / len(f_items)
    for i, (lbl, p50, p95, col) in enumerate(f_items):
        gx = qx0 + i * bw2 + 16
        hw = (bw2 - 36) / 2
        y50 = qh * p50 / max_ms
        y95 = qh * p95 / max_ms
        s.append(f'<rect x="{gx:.1f}" y="{qy0+qh-y50:.1f}" width="{hw:.1f}" height="{y50:.1f}" fill="{col}" rx="2"/>')
        s.append(f'<rect x="{gx+hw+4:.1f}" y="{qy0+qh-y95:.1f}" width="{hw:.1f}" height="{y95:.1f}" fill="{col}" opacity="0.4" rx="2"/>')
        s.append(f'<text x="{gx+hw/2:.1f}" y="{qy0+qh-y50-4:.1f}" text-anchor="middle" class="val">{p50:.1f}</text>')
        s.append(f'<text x="{gx+hw+4+hw/2:.1f}" y="{qy0+qh-y95-4:.1f}" text-anchor="middle" class="axis">{p95:.1f}</text>')
        s.append(f'<text x="{gx+hw+2:.1f}" y="{qy0+qh+16}" text-anchor="middle" class="axis">{esc(lbl)}</text>')

    s.append('</svg>')
    render_svg_to_png('\n'.join(s), out_png)


def chart_rates(res: dict[str, Any], out_png: Path) -> None:
    rates = res.get('rates', {})
    w, h = 860, 350
    s = svg_header(w, h, 'Input Rate Sweep (60, 120, 240, 1000 Hz) — Backlog, Coalescing & Latency',
                   'Continuous 1.25s Left Panel divider drag under autonomous real-time SDL_PushEvent replay')

    hzs = ['60hz', '120hz', '240hz', '1000hz']
    data = []
    for k in hzs:
        a = rates.get(k, {}).get('analysis', {})
        lat = a.get('input_latency', {}).get('total_input_to_gpu_done_ms', {})
        thr = a.get('throughput', {})
        pushes = a.get('replay_pushes', 0)
        rx = thr.get('events_received_total', 0)
        native_coal = max(0, pushes - rx)
        data.append((
            k.replace('hz', ' Hz'),
            lat.get('p50', 0.0), lat.get('p95', 0.0), lat.get('max', 0.0),
            pushes, native_coal, rx, thr.get('max_events_per_frame_batch', 0),
            a.get('fps_shown', 0.0),
        ))

    # Left: Input-to-GPU-Done latency (p50, p95, max)
    px0, py0, pw, ph = 55, 78, 365, 210
    max_lat = max((d[3] for d in data), default=30.0) * 1.18
    s.append(f'<text x="{px0}" y="{py0-10}" class="axis" font-weight="600">Input-to-GPU-Complete Latency (ms): p50 / p95 / max</text>')
    for i in range(5):
        v = max_lat * i / 4.0
        y = py0 + ph - ph * i / 4.0
        s.append(f'<line x1="{px0}" y1="{y:.1f}" x2="{px0+pw}" y2="{y:.1f}" class="grid"/>')
        s.append(f'<text x="{px0-6}" y="{y+3:.1f}" text-anchor="end" class="axis">{v:.0f}</text>')
    bw = pw / len(data)
    for i, d in enumerate(data):
        gx = px0 + i * bw + 8
        tw = (bw - 24) / 3
        for j, (val, col) in enumerate([(d[1], '#2563eb'), (d[2], '#f59e0b'), (d[3], '#ef4444')]):
            bh = ph * val / max_lat
            s.append(f'<rect x="{gx+j*(tw+3):.1f}" y="{py0+ph-bh:.1f}" width="{tw:.1f}" height="{bh:.1f}" fill="{col}" rx="2"/>')
            s.append(f'<text x="{gx+j*(tw+3)+tw/2:.1f}" y="{py0+ph-bh-4:.1f}" text-anchor="middle" font-size="9" fill="#334155">{val:.0f}</text>')
        s.append(f'<text x="{gx+1.5*tw+3:.1f}" y="{py0+ph+16}" text-anchor="middle" class="val">{d[0]}</text>')
        s.append(f'<text x="{gx+1.5*tw+3:.1f}" y="{py0+ph+29}" text-anchor="middle" class="sub">{d[8]:.1f} FPS</text>')

    # Right: Events Processed (blue) vs Native-Coalesced in SDL/si_input (amber)
    qx0, qy0, qw, qh = 480, 78, 355, 210
    max_ev = max((d[4] for d in data), default=100) * 1.15
    s.append(f'<text x="{qx0}" y="{qy0-10}" class="axis" font-weight="600">Injected Events: Processed (blue) vs Coalesced (amber)</text>')
    for i in range(5):
        v = max_ev * i / 4.0
        y = qy0 + qh - qh * i / 4.0
        s.append(f'<line x1="{qx0}" y1="{y:.1f}" x2="{qx0+qw}" y2="{y:.1f}" class="grid"/>')
        s.append(f'<text x="{qx0-6}" y="{y+3:.1f}" text-anchor="end" class="axis">{int(v)}</text>')
    bw2 = qw / len(data)
    for i, d in enumerate(data):
        gx = qx0 + i * bw2 + 22
        tw = bw2 - 44
        hp = max(3.0, qh * d[6] / max_ev)
        hc = qh * d[5] / max_ev
        s.append(f'<rect x="{gx:.1f}" y="{qy0+qh-hp:.1f}" width="{tw:.1f}" height="{hp:.1f}" fill="#2563eb" rx="2"/>')
        s.append(f'<rect x="{gx:.1f}" y="{qy0+qh-hp-hc:.1f}" width="{tw:.1f}" height="{hc:.1f}" fill="#f59e0b" rx="2"/>')
        pct_c = 100.0 * d[5] / max(1, d[4])
        s.append(f'<text x="{gx+tw/2:.1f}" y="{qy0+qh-hp-hc-4:.1f}" text-anchor="middle" class="val">{d[6]}/{d[4]}</text>')
        s.append(f'<text x="{gx+tw/2:.1f}" y="{qy0+qh+16}" text-anchor="middle" class="val">{d[0]}</text>')
        s.append(f'<text x="{gx+tw/2:.1f}" y="{qy0+qh+29}" text-anchor="middle" class="sub">{pct_c:.0f}% coalesced</text>')

    s.append('</svg>')
    render_svg_to_png('\n'.join(s), out_png)


def chart_scenarios(res: dict[str, Any], out_png: Path) -> None:
    scens = res.get('scenarios', {})
    w, h = 920, 490
    s = svg_header(w, h, 'All 13 Representative Scenarios — Frame CPU Duration & Presented Intervals',
                   'Horizontal bar = median (solid), p95 (medium), max (tick) vs 120 Hz (8.33 ms) & 60 Hz (16.67 ms) budgets')

    labels = {
        '01_idle': '01 Idle editor',
        '02_ptr_move_120hz': '02 Pointer move (120Hz)',
        '03_hover_controls': '03 Hover across controls',
        '04_canvas_pan': '04 Canvas pan (Space+drag)',
        '05_canvas_zoom': '05 Canvas zoom (+/-)',
        '06_artboard_move': '06 Artboard move (free)',
        '07_divider_resize_120hz': '07 Panel divider resize',
        '08_autolayout_reorder': '08 Auto-layout reorder',
        '09_text_frame_resize': '09 Text-frame resize',
        '10_inspector_scrub': '10 Inspector numeric scrub',
        '11_reflected_meta_drag': '11 Reflected editor drag',
        '12_text_input': '12 Text input (typing)',
        '13_undo_redo': '13 Undo / Redo',
    }
    rows = []
    for k, lbl in labels.items():
        if k not in scens:
            continue
        a = scens[k].get('analysis', {})
        cpu = a.get('frame_cpu_dur_ms', {})
        itv = a.get('frame_interval_submit_ms', {})
        rows.append((lbl, cpu.get('p50', 0.0), cpu.get('p95', 0.0), cpu.get('max', 0.0),
                     itv.get('p50', 0.0), itv.get('p95', 0.0), a.get('fps_shown', 0.0), a.get('missed_120hz_pct', 0.0)))

    px0, py0, pw, ph = 200, 76, 510, 370
    max_x = max((r[3] for r in rows), default=30.0) * 1.12
    max_x = max(max_x, 25.0)
    for i in range(6):
        v = max_x * i / 5.0
        x = px0 + pw * i / 5.0
        s.append(f'<line x1="{x:.1f}" y1="{py0}" x2="{x:.1f}" y2="{py0+ph}" class="grid"/>')
        s.append(f'<text x="{x:.1f}" y="{py0+ph+15}" text-anchor="middle" class="axis">{v:.0f} ms</text>')

    x120 = px0 + pw * 8.33 / max_x
    x60 = px0 + pw * 16.67 / max_x
    s.append(f'<line x1="{x120:.1f}" y1="{py0}" x2="{x120:.1f}" y2="{py0+ph}" class="budget120"/>')
    s.append(f'<text x="{x120-2:.1f}" y="{py0-6}" text-anchor="end" font-size="9" fill="#ef4444">8.3ms</text>')
    s.append(f'<line x1="{x60:.1f}" y1="{py0}" x2="{x60:.1f}" y2="{py0+ph}" class="budget60"/>')
    s.append(f'<text x="{x60+3:.1f}" y="{py0-6}" text-anchor="start" font-size="9" fill="#d97706">16.7ms</text>')

    rh = ph / max(1, len(rows))
    for i, (lbl, p50, p95, mx, ip50, ip95, fps, m120) in enumerate(rows):
        y = py0 + i * rh + 4
        bh = rh - 9
        w50 = min(pw, pw * p50 / max_x)
        w95 = min(pw, pw * p95 / max_x)
        wmx = min(pw, pw * mx / max_x)
        col = '#ef4444' if p50 > 16.67 else ('#f59e0b' if p50 > 8.33 else '#2563eb')
        s.append(f'<text x="{px0-8}" y="{y+bh*0.72:.1f}" text-anchor="end" class="axis">{esc(lbl)}</text>')
        s.append(f'<rect x="{px0}" y="{y:.1f}" width="{w95:.1f}" height="{bh:.1f}" fill="{col}" opacity="0.28" rx="2"/>')
        s.append(f'<rect x="{px0}" y="{y:.1f}" width="{w50:.1f}" height="{bh:.1f}" fill="{col}" rx="2"/>')
        s.append(f'<line x1="{px0+wmx:.1f}" y1="{y+2:.1f}" x2="{px0+wmx:.1f}" y2="{y+bh-2:.1f}" stroke="#0f172a" stroke-width="1.8"/>')
        s.append(f'<text x="{px0+pw+8}" y="{y+bh*0.72:.1f}" class="axis">p50={p50:.1f} p95={p95:.1f} max={mx:.1f}ms</text>')

    s.append('</svg>')
    render_svg_to_png('\n'.join(s), out_png)


def chart_breakdown_and_experiments(res: dict[str, Any], out_png: Path) -> None:
    exps = res.get('experiments', {})
    base = exps.get('exp_baseline', {}).get('analysis', {})
    stages = base.get('stages', {})

    w, h = 920, 420
    s = svg_header(w, h, 'Subsystem CPU/Wait Attribution & Controlled Isolation Experiments',
                   'Left: p50 stage durations during 120Hz divider resize · Right: causal isolation experiment comparison')

    # Left: Subsystem stages (horizontal bars)
    stage_order = [
        ('HandleEvents', 'HandleEvents (drag preview)', '#8b5cf6'),
        ('FigmaDrawLive', 'FigmaDrawLive (shell+layers+insp)', '#2563eb'),
        ('FigmaDrawReflected', 'FigmaDrawReflected (self-reflect)', '#0ea5e9'),
        ('FigmaDrawOverlay', 'FigmaDrawOverlay (ghost+HUD)', '#06b6d4'),
        ('BuildGpuScopes', 'BuildGpuScopes', '#14b8a6'),
        ('UploadPrepare', 'UploadPrepare (prepare+pack+atlas)', '#f59e0b'),
        ('GfxWaitTimeline', 'GfxWaitTimeline (serial-1 sync!)', '#ef4444'),
        ('GfxAcquire', 'GfxAcquire (CAMetalDrawable)', '#ec4899'),
        ('GfxUpload', 'GfxUploadBufferRelocated', '#f97316'),
        ('ForceAndGC', 'ForceAndGC + GC1_minor', '#64748b'),
    ]
    l_items = []
    for k, lbl, col in stage_order:
        st = stages.get(k, {}).get('all_frames', {})
        p50 = st.get('p50', 0.0)
        p95 = st.get('p95', 0.0)
        if p50 > 0.005 or p95 > 0.005:
            l_items.append((lbl, p50, p95, col))

    lx0, ly0, lw, lh = 195, 76, 250, 295
    lmax = max((max(x[1], x[2]) for x in l_items), default=10.0) * 1.25
    s.append(f'<text x="{lx0}" y="{ly0-10}" class="axis" font-weight="600">Stage Duration (ms): p50 (solid) / p95 (tint)</text>')
    for i in range(5):
        v = lmax * i / 4.0
        x = lx0 + lw * i / 4.0
        s.append(f'<line x1="{x:.1f}" y1="{ly0}" x2="{x:.1f}" y2="{ly0+lh}" class="grid"/>')
        s.append(f'<text x="{x:.1f}" y="{ly0+lh+15}" text-anchor="middle" class="axis">{v:.1f}</text>')
    rh = lh / max(1, len(l_items))
    for i, (lbl, p50, p95, col) in enumerate(l_items):
        y = ly0 + i * rh + 4
        bh = rh - 8
        s.append(f'<text x="{lx0-6}" y="{y+bh*0.72:.1f}" text-anchor="end" class="axis">{esc(lbl)}</text>')
        s.append(f'<rect x="{lx0}" y="{y:.1f}" width="{lw*p95/lmax:.1f}" height="{bh:.1f}" fill="{col}" opacity="0.28" rx="2"/>')
        s.append(f'<rect x="{lx0}" y="{y:.1f}" width="{lw*p50/lmax:.1f}" height="{bh:.1f}" fill="{col}" rx="2"/>')
        s.append(f'<text x="{lx0+lw*p95/lmax+4:.1f}" y="{y+bh*0.72:.1f}" class="val">{p50:.2f}/{p95:.2f}</text>')

    # Right: Isolation experiments
    e_order = [
        ('exp_baseline', 'Baseline (full)', '#334155'),
        ('exp_unreflected', 'Unreflected', '#0ea5e9'),
        ('exp_text_free', 'Text-free rects', '#10b981'),
        ('exp_no_present', 'No GPU present', '#f59e0b'),
        ('exp_static_scene', 'Static scene only', '#8b5cf6'),
        ('exp_state_only', 'State transitions only', '#64748b'),
    ]
    r_items = []
    for k, lbl, col in e_order:
        a = exps.get(k, {}).get('analysis', {})
        cpu = a.get('frame_cpu_dur_ms', {})
        r_items.append((lbl, cpu.get('p50', 0.0), cpu.get('p95', 0.0), a.get('fps_shown', 0.0), col))

    rx0, ry0, rw, rh_tot = 605, 76, 260, 295
    rmax = max((max(x[1], x[2]) for x in r_items), default=15.0) * 1.25
    s.append(f'<text x="{rx0}" y="{ry0-10}" class="axis" font-weight="600">Isolation Experiments: Frame CPU p50/p95 (ms)</text>')
    for i in range(5):
        v = rmax * i / 4.0
        x = rx0 + rw * i / 4.0
        s.append(f'<line x1="{x:.1f}" y1="{ry0}" x2="{x:.1f}" y2="{ry0+rh_tot}" class="grid"/>')
        s.append(f'<text x="{x:.1f}" y="{ry0+rh_tot+15}" text-anchor="middle" class="axis">{v:.1f}</text>')
    erh = rh_tot / max(1, len(r_items))
    for i, (lbl, p50, p95, fps, col) in enumerate(r_items):
        y = ry0 + i * erh + 8
        bh = erh - 16
        s.append(f'<text x="{rx0-8}" y="{y+bh*0.72:.1f}" text-anchor="end" class="axis">{esc(lbl)}</text>')
        s.append(f'<rect x="{rx0}" y="{y:.1f}" width="{rw*p95/rmax:.1f}" height="{bh:.1f}" fill="{col}" opacity="0.28" rx="2"/>')
        s.append(f'<rect x="{rx0}" y="{y:.1f}" width="{rw*p50/rmax:.1f}" height="{bh:.1f}" fill="{col}" rx="2"/>')
        val_txt = f'{p50:.1f}ms' if p50 > 0 else '0.08ms/ev (95 rev/s)'
        s.append(f'<text x="{rx0+rw*p95/rmax+4:.1f}" y="{y+bh*0.72:.1f}" class="val">{val_txt}</text>')

    s.append('</svg>')
    render_svg_to_png('\n'.join(s), out_png)


def chart_trajectory(res: dict[str, Any], out_png: Path) -> None:
    sc = res.get('scenarios', {}).get('07_divider_resize_120hz', {}).get('analysis', {})
    pts = [p for p in sc.get('traj_sample', []) if p.get('ptr_x', 0) > 0]
    w, h = 900, 380
    s = svg_header(w, h, 'Visual Jank Trajectory — Pointer X vs Computed Panel Width & Frame Intervals',
                   '120 Hz Left Panel divider sinusoidal drag: comparing raw pointer displacement vs presented object response over time')
    if len(pts) < 3:
        s.append('<text x="40" y="180" class="axis">Insufficient trajectory samples captured.</text></svg>')
        render_svg_to_png('\n'.join(s), out_png)
        return

    px0, py0, pw, ph = 65, 76, 795, 165
    t0 = pts[0]['t_ms']
    t1 = max(p['gpu_done_ms'] for p in pts)
    span_t = max(1.0, t1 - t0)
    base_px = pts[0]['ptr_x']
    base_cw = pts[0]['cand_w'] or pts[0]['obj_w']
    d_ptr = [p['ptr_x'] - base_px for p in pts]
    d_obj = [(p['cand_w'] or p['obj_w']) - base_cw for p in pts]
    ymin = min(min(d_ptr), min(d_obj)) - 10
    ymax = max(max(d_ptr), max(d_obj)) + 10
    yrng = max(1.0, ymax - ymin)

    for i in range(5):
        v = ymin + yrng * i / 4.0
        y = py0 + ph - ph * i / 4.0
        s.append(f'<line x1="{px0}" y1="{y:.1f}" x2="{px0+pw}" y2="{y:.1f}" class="grid"/>')
        s.append(f'<text x="{px0-8}" y="{y+3:.1f}" text-anchor="end" class="axis">{v:+.0f} pt</text>')

    ptr_poly = ' '.join(f'{px0 + pw*(p["t_ms"]-t0)/span_t:.1f},{py0 + ph - ph*(dp-ymin)/yrng:.1f}' for p, dp in zip(pts, d_ptr))
    obj_poly = ' '.join(f'{px0 + pw*(p["gpu_done_ms"]-t0)/span_t:.1f},{py0 + ph - ph*(do-ymin)/yrng:.1f}' for p, do in zip(pts, d_obj))
    s.append(f'<polyline fill="none" stroke="#2563eb" stroke-width="2" points="{ptr_poly}"/>')
    s.append(f'<polyline fill="none" stroke="#ef4444" stroke-width="1.8" stroke-dasharray="4,2" points="{obj_poly}"/>')
    s.append(f'<rect x="{px0+10}" y="{py0-14}" width="12" height="3" fill="#2563eb"/><text x="{px0+26}" y="{py0-9}" class="leg">Pointer Δx (at frame start)</text>')
    s.append(f'<rect x="{px0+215}" y="{py0-14}" width="12" height="3" fill="#ef4444"/><text x="{px0+231}" y="{py0-9}" class="leg">Panel Δwidth (at GPU timeline complete)</text>')

    # Lower panel: Inter-frame delta (ms) bars
    by0, bh = 268, 72
    s.append(f'<text x="{px0}" y="{by0-6}" class="axis" font-weight="600">Presented Frame Interval Δt (ms) — red line = 8.33 ms (120 Hz)</text>')
    dts = [(pts[i]['gpu_done_ms'] - pts[i - 1]['gpu_done_ms']) for i in range(1, len(pts))]
    max_dt = max(max(dts, default=16.0), 18.0) * 1.15
    y120 = by0 + bh - bh * 8.33 / max_dt
    s.append(f'<line x1="{px0}" y1="{y120:.1f}" x2="{px0+pw}" y2="{y120:.1f}" class="budget120"/>')
    for i, dt in enumerate(dts):
        x = px0 + pw * (pts[i + 1]['gpu_done_ms'] - t0) / span_t
        bar_h = bh * min(dt, max_dt) / max_dt
        col = '#ef4444' if dt > 16.67 else ('#f59e0b' if dt > 9.5 else '#2563eb')
        s.append(f'<line x1="{x:.1f}" y1="{by0+bh:.1f}" x2="{x:.1f}" y2="{by0+bh-bar_h:.1f}" stroke="{col}" stroke-width="3"/>')
    for i in range(5):
        tm = span_t * i / 4.0
        x = px0 + pw * i / 4.0
        s.append(f'<text x="{x:.1f}" y="{by0+bh+16}" text-anchor="middle" class="axis">{tm:.0f} ms</text>')

    s.append('</svg>')
    render_svg_to_png('\n'.join(s), out_png)


def chart_scaling(res: dict[str, Any], out_png: Path) -> None:
    lines = res.get('scaling', {}).get('lines', [])
    w, h = 860, 360
    s = svg_header(w, h, 'Document Scaling Curve (10 → 100 → 1,000 → 10,000 Nodes)',
                   'Log-log scaling of cold layout, warm 1-node edit layout, drawing construction, and clim_render/prepare')

    def parse_kv(line: str, k: str) -> float:
        for tok in line.split():
            if tok.startswith(k + '='):
                return float(tok.split('=')[1].strip('",)]'))
        return 0.0

    pts = []
    for l in lines:
        if 'actual_nodes=' not in l:
            continue
        n = parse_kv(l, 'actual_nodes') or parse_kv(l, 'n')
        pts.append((
            n,
            parse_kv(l, 'cold_lay_us') / 1000.0,
            parse_kv(l, 'warm_lay_us') / 1000.0,
            parse_kv(l, 'drw_us') / 1000.0,
            parse_kv(l, 'prep_us') / 1000.0,
        ))
    pts.sort(key=lambda x: x[0])
    if not pts:
        s.append('<text x="40" y="180" class="axis">No scaling data.</text></svg>')
        render_svg_to_png('\n'.join(s), out_png)
        return

    px0, py0, pw, ph = 75, 76, 735, 225
    lx_min, lx_max = 0.9, 4.15  # log10(8)..log10(14000)
    ly_min, ly_max = -1.0, 5.2  # 0.1ms .. 150,000ms

    def tx(n: float) -> float:
        return px0 + pw * (math.log10(max(1.0, n)) - lx_min) / (lx_max - lx_min)

    def ty(ms: float) -> float:
        v = max(0.1, ms)
        return py0 + ph - ph * (math.log10(v) - ly_min) / (ly_max - ly_min)

    for exp_y in (-1, 0, 1, 2, 3, 4, 5):
        y = ty(10.0 ** exp_y)
        s.append(f'<line x1="{px0}" y1="{y:.1f}" x2="{px0+pw}" y2="{y:.1f}" class="grid"/>')
        lbl = f'{10**exp_y:,.0f} ms' if exp_y >= 0 else '0.1 ms'
        s.append(f'<text x="{px0-8}" y="{y+3:.1f}" text-anchor="end" class="axis">{lbl}</text>')
    for exp_x in (1, 2, 3, 4):
        x = tx(10.0 ** exp_x)
        s.append(f'<line x1="{x:.1f}" y1="{py0}" x2="{x:.1f}" y2="{py0+ph}" class="grid"/>')
        s.append(f'<text x="{x:.1f}" y="{py0+ph+16}" text-anchor="middle" class="axis">{10**exp_x:,} nodes</text>')

    y120 = ty(8.33)
    s.append(f'<line x1="{px0}" y1="{y120:.1f}" x2="{px0+pw}" y2="{y120:.1f}" class="budget120"/>')
    s.append(f'<text x="{px0+pw-4}" y="{y120-4:.1f}" text-anchor="end" class="axis" fill="#ef4444">8.33 ms (120 Hz budget)</text>')

    series = [
        (1, 'Cold layout (ms)', '#94a3b8'),
        (2, 'Warm 1-node edit layout (ms)', '#2563eb'),
        (3, 'Drawing construction (ms)', '#10b981'),
        (4, 'clim_render/prepare (ms)', '#ef4444'),
    ]
    for idx, (col_i, name, col) in enumerate(series):
        poly = ' '.join(f'{tx(p[0]):.1f},{ty(p[col_i]):.1f}' for p in pts)
        s.append(f'<polyline fill="none" stroke="{col}" stroke-width="2.2" points="{poly}"/>')
        for p in pts:
            x, y = tx(p[0]), ty(p[col_i])
            s.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="3.5" fill="{col}"/>')
            dy = -5 if col_i in (1, 4) else 12
            s.append(f'<text x="{x+5:.1f}" y="{y+dy:.1f}" font-size="9" fill="{col}">{p[col_i]:.1f}</text>')
        lx = px0 + 14 + idx * 185
        s.append(f'<rect x="{lx}" y="{py0+ph+32}" width="12" height="3.5" fill="{col}"/>')
        s.append(f'<text x="{lx+16}" y="{py0+ph+37}" class="leg">{esc(name)}</text>')
    # Mark 10,000-node O(N^2) timeout boundary
    x10k, y120s = tx(10000), ty(120000.0)
    s.append(f'<line x1="{tx(pts[-1][0]):.1f}" y1="{ty(pts[-1][1]):.1f}" x2="{x10k:.1f}" y2="{y120s:.1f}" stroke="#94a3b8" stroke-width="1.6" stroke-dasharray="4,3"/>')
    s.append(f'<circle cx="{x10k:.1f}" cy="{y120s:.1f}" r="4.5" fill="none" stroke="#ef4444" stroke-width="2"/>')
    s.append(f'<text x="{x10k-6:.1f}" y="{y120s+14:.1f}" text-anchor="end" font-size="9.5" font-weight="600" fill="#ef4444">10k: &gt;120s TIMEOUT (O(N²) cache)</text>')

    s.append('</svg>')
    render_svg_to_png('\n'.join(s), out_png)


def main() -> None:
    res_path = Path(sys.argv[1])
    out_dir = Path(sys.argv[2])
    out_dir.mkdir(parents=True, exist_ok=True)
    res = json.loads(res_path.read_text())
    chart_modes(res, out_dir / 'chart_01_modes_overhead.png')
    chart_rates(res, out_dir / 'chart_02_rate_sweep.png')
    chart_scenarios(res, out_dir / 'chart_03_scenarios_pacing.png')
    chart_breakdown_and_experiments(res, out_dir / 'chart_04_cpu_gpu_breakdown.png')
    chart_trajectory(res, out_dir / 'chart_05_visual_jank_trajectory.png')
    chart_scaling(res, out_dir / 'chart_06_doc_scaling.png')
    print(f'Generated 6 Retina PNG charts in {out_dir}')


if __name__ == '__main__':
    main()

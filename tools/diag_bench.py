#!/usr/bin/env python3
"""
Shrine Spatial Desktop & Metacircular Figma — Autonomous Real-Time Performance
Diagnostic Harness, Trace Analyzer, and Chart Generator.

Zero performance optimisations: preserves normal application behaviour while
executing Modes C/D/E, input-rate sweeps (60/120/240/1000 Hz), all 13
representative interactive scenarios, 10..10000 node scaling benchmarks, and
controlled isolation experiments.
"""
from __future__ import annotations

import argparse
import json
import math
import os
import resource
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
import zlib
import struct
from collections import Counter, defaultdict
from pathlib import Path
from typing import Any

ROOT = Path('/Users/test/dev/reaver-two')
DEFAULT_WISP = Path('/Users/test/dev/enki-three/build/release-sljit/bin/wisp')
DEBUG_WISP = Path('/Users/test/dev/enki-three/build/debug/bin/wisp')
PROFILE_WISP = Path('/Users/test/dev/enki-three/build/profile-sljit/bin/wisp')
PGO_WISP = Path('/Users/test/dev/enki-three/result/bin/wisp')
OUT_BASE = Path('/Users/test/.gemini/antigravity/brain/acbb43c4-5c9e-4f55-9d50-9cda8e9c479d/scratch/diag_runs')

sys.path.insert(0, str(ROOT / 'x'))
import test_runner as tr
import test_artifact_cache as tac


def pct(sorted_vals: list[float], p: float) -> float:
    if not sorted_vals:
        return 0.0
    if len(sorted_vals) == 1:
        return sorted_vals[0]
    k = (len(sorted_vals) - 1) * (p / 100.0)
    f = math.floor(k)
    c = math.ceil(k)
    if f == c:
        return sorted_vals[int(k)]
    return sorted_vals[f] * (c - k) + sorted_vals[c] * (k - f)


def summarize(vals: list[float]) -> dict[str, float | int]:
    if not vals:
        return {'n': 0, 'min': 0.0, 'p50': 0.0, 'p90': 0.0, 'p95': 0.0, 'p99': 0.0, 'max': 0.0, 'mean': 0.0, 'std': 0.0}
    s = sorted(vals)
    mean = sum(s) / len(s)
    std = statistics.pstdev(s) if len(s) > 1 else 0.0
    return {
        'n': len(s),
        'min': round(s[0], 3),
        'p50': round(pct(s, 50), 3),
        'p90': round(pct(s, 90), 3),
        'p95': round(pct(s, 95), 3),
        'p99': round(pct(s, 99), 3),
        'max': round(s[-1], 3),
        'mean': round(mean, 3),
        'std': round(std, 3),
    }


def prepare_runner_snap(wisp: Path, work_dir: Path) -> Path:
    snap = work_dir / 'snap'
    if (snap / 'arena.dat').exists():
        return snap
    work_dir.mkdir(parents=True, exist_ok=True)
    os.environ['WISP'] = str(wisp)
    base = tr.stage(str(wisp), False, 300)
    tac.prepare(str(wisp), base, ROOT / 'src', ['tests/figma_diag_runner'], snap, 300)
    return snap


def run_foil_fn(wisp: Path, work_dir: Path, fn_name: str, gui: bool = False,
                extra_env: dict[str, str] | None = None, timeout: int = 120) -> tuple[int, str, float, float]:
    source = (
        '(#bind foil (#module foil-new-env))\n'
        '(#bind tc (#module foil-test-cache))\n'
        '(define entry (tc:module (Unpin fixture_cache) "tests/figma_diag_runner"))\n'
        f'(define fn (foil:source-entry-val ["figma_diag_runner" "{fn_name}"] (foil:perc-subject entry)))\n'
        '(print ["DIAG-RESULT" (fn 0)])\n'
        '(print "TEST-RUN-DONE")\n'
    )
    cmd = [str(wisp)]
    if gui:
        cmd.append('--gui')
    cmd += [
        '--file-mount', f'/foil={ROOT / "src" / "foil"}',
        '--file-mount', f'/reaver={ROOT / "src" / "reaver"}',
        'snap', 'root', '_',
    ]
    env = os.environ.copy()
    env['PL_CODECACHE'] = '1'
    if extra_env:
        env.update(extra_env)
    ru0 = resource.getrusage(resource.RUSAGE_CHILDREN)
    t0 = time.monotonic()
    p = subprocess.run(
        cmd,
        cwd=str(work_dir),
        input=source.encode(),
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        env=env,
        timeout=timeout,
    )
    wall = time.monotonic() - t0
    ru1 = resource.getrusage(resource.RUSAGE_CHILDREN)
    cpu = (ru1.ru_utime - ru0.ru_utime) + (ru1.ru_stime - ru0.ru_stime)
    return p.returncode, p.stdout.decode(errors='replace'), wall, cpu


def parse_hit_coords(output: str) -> dict[str, tuple[int, int, int, int, int, int]]:
    """Parse print_hit_coords output into key -> (cx, cy, x, y, w, h)."""
    import re
    hits: dict[str, tuple[int, int, int, int, int, int]] = {}
    for m in re.finditer(r'"((?:node|manip|tool|rhandle)\|[^"]+)"', output):
        parts = m.group(1).split('|')
        kind = parts[0]
        if kind == 'node' and len(parts) >= 5:
            _, mnt, nid, cxy, rect = parts[:5]
            cx, cy = (int(v) for v in cxy.split(','))
            rx, ry, rw, rh = (int(v) for v in rect.split(','))
            hits[f'node:{mnt}:{nid}'] = (cx, cy, rx, ry, rw, rh)
        elif kind == 'manip' and len(parts) >= 7:
            _, role, mnt, nid, sub, cxy, rect = parts[:7]
            cx, cy = (int(v) for v in cxy.split(','))
            rx, ry, rw, rh = (int(v) for v in rect.split(','))
            hits[f'manip:{role}:{mnt}:{nid}:{sub}'] = (cx, cy, rx, ry, rw, rh)
            hits[f'manip:{role}:{nid}'] = (cx, cy, rx, ry, rw, rh)
            hits[f'manip:{role}'] = (cx, cy, rx, ry, rw, rh)
        elif kind == 'tool' and len(parts) >= 5:
            _, act, arg, cxy, rect = parts[:5]
            cx, cy = (int(v) for v in cxy.split(','))
            rx, ry, rw, rh = (int(v) for v in rect.split(','))
            hits[f'tool:{act}:{arg}'] = (cx, cy, rx, ry, rw, rh)
        elif kind == 'rhandle' and len(parts) >= 4:
            _, mnt, nid, cxy = parts[:4]
            cx, cy = (int(v) for v in cxy.split(','))
            hits[f'rhandle:{mnt}:{nid}'] = (cx, cy, cx - 4, cy - 4, 8, 8)
    return hits


def write_csv(path: Path, rows: list[tuple[float, str, float, float, int, str]]) -> Path:
    lines = ['# t_ms,kind,a,b,c,text']
    for t_ms, kind, a, b, c, text in rows:
        lines.append(f'{t_ms:.3f},{kind},{a:.2f},{b:.2f},{c},{text}')
    path.write_text('\n'.join(lines) + '\n')
    return path


def gen_linear_drag(x0: float, y0: float, x1: float, y1: float, dur_ms: float, hz: float,
                    button: int = 1, start_ms: float = 20.0, hold_end_ms: float = 120.0,
                    oscillate: bool = False) -> list[tuple[float, str, float, float, int, str]]:
    rows: list[tuple[float, str, float, float, int, str]] = []
    rows.append((0.0, 'move', x0, y0, 0, ''))
    rows.append((start_ms, 'down', x0, y0, button, ''))
    step_ms = 1000.0 / hz
    n_steps = max(1, int(dur_ms / step_ms))
    for i in range(1, n_steps + 1):
        u = i / n_steps
        if oscillate:
            # Smooth back-and-forth sinusoidal drag
            s = 0.5 - 0.5 * math.cos(2.0 * math.pi * u)
        else:
            s = u
        x = x0 + (x1 - x0) * s
        y = y0 + (y1 - y0) * s
        rows.append((start_ms + i * step_ms, 'move', x, y, 0, ''))
    end_t = start_ms + dur_ms
    fx = x0 if oscillate else x1
    fy = y0 if oscillate else y1
    rows.append((end_t + 10.0, 'up', fx, fy, button, ''))
    rows.append((end_t + hold_end_ms, 'quit', 0, 0, 0, ''))
    return rows


def build_all_trajectories(hits: dict[str, tuple[int, int, int, int, int, int]], traj_dir: Path) -> dict[str, Path]:
    traj_dir.mkdir(parents=True, exist_ok=True)
    out: dict[str, Path] = {}

    def h(key: str, default: tuple[int, int]) -> tuple[int, int]:
        if key in hits:
            return hits[key][0], hits[key][1]
        return default

    # Landmarks (exact keys from print_hit_coords)
    div_left = h('manip:divider:left_panel', (296, 400))
    canvas_bg = h('manip:canvas-bg', (635, 414))
    art_title = h('manip:artboard-title', (407, 212))
    tb_undo = h('node:reflect:tb_undo', (659, 244))
    tb_zoom_in = h('node:live:tb_zoom_in', (360, 112))
    tb_zoom_out = h('node:live:tb_zoom_out', (270, 112))
    refl_left = h('node:reflect:left_panel', (430, 444))
    refl_insp = h('node:reflect:inspector_host', (835, 444))
    rhandle_lp = h('rhandle:reflect:left_panel', (545, 444))
    live_insp_w = h('manip:scrub:/app/figma/shell:left_panel:w', (1065, 245))
    live_insp_lbl = h('node:live:insp_label_field', (1065, 340))
    live_tb_undo = h('node:live:tb_undo', (410, 112))

    # 1. Idle editor (1.5s)
    out['01_idle'] = write_csv(traj_dir / '01_idle.csv', [
        (1500.0, 'quit', 0, 0, 0, ''),
    ])

    # 2. Continuous pointer movement (120Hz, 1.5s, no button down)
    rows = []
    step = 1000.0 / 120.0
    for i in range(180):
        u = i / 180.0
        x = 340.0 + 500.0 * (0.5 - 0.5 * math.cos(2 * math.pi * u))
        y = 220.0 + 280.0 * math.sin(2 * math.pi * u) * 0.5
        rows.append((i * step, 'move', x, y, 0, ''))
    rows.append((1600.0, 'quit', 0, 0, 0, ''))
    out['02_ptr_move_120hz'] = write_csv(traj_dir / '02_ptr_move_120hz.csv', rows)

    # 3. Hover across controls (toolbar + layers + inspector)
    rows = []
    pts = [
        live_tb_undo, tb_zoom_out, tb_zoom_in,
        (160, 220), (160, 260), (160, 300), (160, 340),
        live_insp_lbl, live_insp_w, (1050, 340), (1050, 390),
    ]
    t = 0.0
    for rep in range(4):
        for j in range(len(pts) - 1):
            x0, y0 = pts[j]
            x1, y1 = pts[j + 1]
            for s in range(4):
                u = s / 4.0
                rows.append((t, 'move', x0 + (x1 - x0) * u, y0 + (y1 - y0) * u, 0, ''))
                t += 8.333
    rows.append((t + 100.0, 'quit', 0, 0, 0, ''))
    out['03_hover_controls'] = write_csv(traj_dir / '03_hover_controls.csv', rows)

    # 4. Canvas panning (Space down + 120Hz drag + Space up)
    rows = [
        (0.0, 'move', canvas_bg[0], canvas_bg[1], 0, ''),
        (20.0, 'key_down', 44, 0, 32, ''),  # SDL_SCANCODE_SPACE = 44
        (35.0, 'down', canvas_bg[0], canvas_bg[1], 1, ''),
    ]
    for i in range(1, 150):
        u = i / 150.0
        x = canvas_bg[0] + 120.0 * math.sin(2 * math.pi * u)
        y = canvas_bg[1] + 70.0 * math.cos(2 * math.pi * u) - 70.0
        rows.append((35.0 + i * 8.333, 'move', x, y, 0, ''))
    end_t = 35.0 + 150 * 8.333
    rows.append((end_t + 10.0, 'up', canvas_bg[0], canvas_bg[1], 1, ''))
    rows.append((end_t + 25.0, 'key_up', 44, 0, 32, ''))
    rows.append((end_t + 120.0, 'quit', 0, 0, 0, ''))
    out['04_canvas_pan'] = write_csv(traj_dir / '04_canvas_pan.csv', rows)

    # 5. Canvas zooming (12 Zoom+/Zoom- clicks)
    rows = []
    t = 40.0
    for i in range(6):
        rows.append((t, 'move', tb_zoom_in[0], tb_zoom_in[1], 0, ''))
        rows.append((t + 5, 'down', tb_zoom_in[0], tb_zoom_in[1], 1, ''))
        rows.append((t + 20, 'up', tb_zoom_in[0], tb_zoom_in[1], 1, ''))
        t += 110.0
    for i in range(6):
        rows.append((t, 'move', tb_zoom_out[0], tb_zoom_out[1], 0, ''))
        rows.append((t + 5, 'down', tb_zoom_out[0], tb_zoom_out[1], 1, ''))
        rows.append((t + 20, 'up', tb_zoom_out[0], tb_zoom_out[1], 1, ''))
        t += 110.0
    rows.append((t + 120.0, 'quit', 0, 0, 0, ''))
    out['05_canvas_zoom'] = write_csv(traj_dir / '05_canvas_zoom.csv', rows)

    # 6. Free object / Artboard title move (120Hz)
    out['06_artboard_move'] = write_csv(
        traj_dir / '06_artboard_move.csv',
        gen_linear_drag(art_title[0], art_title[1], art_title[0] + 90, art_title[1] + 40, 1250.0, 120.0, oscillate=True),
    )

    # 7. Panel divider resize — RATE SWEEP at 60, 120, 240, 1000 Hz!
    for hz in (60, 120, 240, 1000):
        key = f'07_divider_resize_{hz}hz'
        out[key] = write_csv(
            traj_dir / f'{key}.csv',
            gen_linear_drag(div_left[0], div_left[1], div_left[0] + 110, div_left[1], 1250.0, float(hz), oscillate=True),
        )

    # 8. Auto-layout child reordering (drag reflected tb_undo right across siblings and back)
    out['08_autolayout_reorder'] = write_csv(
        traj_dir / '08_autolayout_reorder.csv',
        gen_linear_drag(tb_undo[0], tb_undo[1], tb_undo[0] + 190, tb_undo[1], 1250.0, 120.0, oscillate=True),
    )

    # 9. Text-containing frame resizing (drag reflected left_panel east resize handle, already selected at startup)
    edge_x, edge_y = rhandle_lp
    out['09_text_frame_resize'] = write_csv(
        traj_dir / '09_text_frame_resize.csv',
        gen_linear_drag(edge_x, edge_y, edge_x + 70, edge_y, 1250.0, 120.0, oscillate=True),
    )

    # 10. Inspector numeric scrubbing (Width field label scrub on already-selected left_panel)
    out['10_inspector_scrub'] = write_csv(
        traj_dir / '10_inspector_scrub.csv',
        gen_linear_drag(live_insp_w[0], live_insp_w[1], live_insp_w[0] + 90, live_insp_w[1], 1250.0, 120.0, oscillate=True),
    )

    # 11. Reflected editor manipulation (drag reflected inspector_host across workspace -> live reflow!)
    out['11_reflected_meta_drag'] = write_csv(
        traj_dir / '11_reflected_meta_drag.csv',
        gen_linear_drag(refl_insp[0], refl_insp[1], refl_left[0] - 20, refl_insp[1], 1250.0, 120.0, oscillate=True),
    )

    # 12. Text input (select reflected tb_undo so label is editable, click live insp_label_field, type 12 chars + Return)
    rows = [
        (0.0, 'move', tb_undo[0], tb_undo[1], 0, ''),
        (20.0, 'down', tb_undo[0], tb_undo[1], 1, ''),
        (160.0, 'up', tb_undo[0], tb_undo[1], 1, ''),
        (320.0, 'move', live_insp_lbl[0], live_insp_lbl[1], 0, ''),
        (340.0, 'down', live_insp_lbl[0], live_insp_lbl[1], 1, ''),
        (480.0, 'up', live_insp_lbl[0], live_insp_lbl[1], 1, ''),
    ]
    t = 650.0
    for ch in 'PerfDiag2026':
        rows.append((t, 'text', 0, 0, 0, ch))
        t += 150.0
    rows.append((t + 60.0, 'key_down', 40, 0, 13, ''))  # Return
    rows.append((t + 90.0, 'key_up', 40, 0, 13, ''))
    rows.append((t + 260.0, 'quit', 0, 0, 0, ''))
    out['12_text_input'] = write_csv(traj_dir / '12_text_input.csv', rows)

    # 13. Undo / Redo (perform 2 divider drags then 8 Cmd+Z / Cmd+Shift+Z transitions)
    rows = [
        (0.0, 'move', div_left[0], div_left[1], 0, ''),
        (20.0, 'down', div_left[0], div_left[1], 1, ''),
        (170.0, 'move', div_left[0] + 55, div_left[1], 0, ''),
        (320.0, 'up', div_left[0] + 55, div_left[1], 1, ''),
        (480.0, 'move', div_left[0] + 55, div_left[1], 0, ''),
        (500.0, 'down', div_left[0] + 55, div_left[1], 1, ''),
        (650.0, 'move', div_left[0] + 100, div_left[1], 0, ''),
        (800.0, 'up', div_left[0] + 100, div_left[1], 1, ''),
    ]
    t = 960.0
    # SDL_SCANCODE_Z = 29; LGUI = 1024, LSHIFT = 1
    for i in range(4):
        rows.append((t, 'key_down', 29, 1024, 122, ''))
        rows.append((t + 25, 'key_up', 29, 1024, 122, ''))
        t += 180.0
        rows.append((t, 'key_down', 29, 1025, 122, ''))
        rows.append((t + 25, 'key_up', 29, 1025, 122, ''))
        t += 180.0
    rows.append((t + 200.0, 'quit', 0, 0, 0, ''))
    out['13_undo_redo'] = write_csv(traj_dir / '13_undo_redo.csv', rows)

    return out


def analyze_trace(jsonl_path: Path, refresh_hz: float = 120.0) -> dict[str, Any]:
    """Parse <prefix>.events.jsonl and compute full latency, pacing, throughput, CPU, GC, GPU, and trajectory stats."""
    events: list[dict[str, Any]] = []
    with jsonl_path.open() as f:
        for line in f:
            line = line.strip()
            if line:
                events.append(json.loads(line))
    events.sort(key=lambda e: e['t'])

    # Clock sync: mono_ns - sdl_ns
    clock_off = 0
    for e in events:
        if e['k'] == 1:  # AX_DK_CLOCK_SYNC
            clock_off = e['a'] - e['b']
            break

    # Active replay window: between first and last non-quit replay_push
    replay_pushes = [e for e in events if e['k'] == 16 and e['c'] != 0x100]  # exclude SDL_EVENT_QUIT=0x100
    t_active_lo = replay_pushes[0]['t'] if replay_pushes else (events[0]['t'] if events else 0)
    t_active_hi = (replay_pushes[-1]['t'] + 100_000_000) if replay_pushes else (events[-1]['t'] if events else 0)
    active_dur_s = max(1e-6, (t_active_hi - t_active_lo) / 1e9)

    def in_active(ts: int) -> bool:
        return t_active_lo <= ts <= t_active_hi

    # Replay push jitter & arrival->OS_SDL_RX latency
    push_jitter_ms: list[float] = []
    push_by_ts: dict[int, dict[str, Any]] = {}
    for e in replay_pushes:
        push_jitter_ms.append((e['t'] - e['b']) / 1e6)
        push_by_ts[e['t']] = e

    # Match OS_SDL_RX (k=17) using sdl_ts_ns (b) -> mono_ns = b + clock_off
    sdl_rx_lat_ms: list[float] = []
    os_rx_events = [e for e in events if e['k'] == 17 and in_active(e['t'])]
    for e in os_rx_events:
        if clock_off and e['b']:
            sent_mono = e['b'] + clock_off
            if e['t'] >= sent_mono and (e['t'] - sent_mono) < 500_000_000:
                sdl_rx_lat_ms.append((e['t'] - sent_mono) / 1e6)

    # Match GfxSubmitAndPresent (k=84, c=1) with GpuTimelineDone (k=85)
    submits: dict[int, dict[str, Any]] = {}
    gpu_done: dict[int, dict[str, Any]] = {}
    for e in events:
        if e['k'] == 84 and e['c'] == 1:
            submits[e['a']] = e
        elif e['k'] == 85:
            gpu_done[e['a']] = e

    # Frame reconstruction: match FRAME_BEGIN (160) .. FRAME_END (161)
    frames: dict[int, dict[str, Any]] = {}
    cur_fid = 0
    span_starts: dict[tuple[int, int], int] = {}

    # Track per-frame breakdown
    for e in events:
        k = e['k']
        t = e['t']
        ph = e['ph']
        if k == 160:  # FRAME_BEGIN
            fid = e['a']
            cur_fid = fid
            frames[fid] = {
                'fid': fid, 't0': t, 't1': t, 'serial': e['b'], 'rev0': e['c'],
                'dirty0': e['d'], 'shown': 0, 'ev_count': 0, 'newest_ev_sdl_ts': 0,
                'stages_ms': defaultdict(float), 'gcs': [], 'gpu_waits': [],
                'acquires': [], 'uploads': [], 'ctrl_waits': [], 'amp': {}, 'alloc': {},
                'traj': None, 'cand': None, 'submit_t': 0, 'gpu_done_t': 0,
                'in_flight': 0, 'rev1': e['c'], 'heap_reused': 0,
            }
        elif k == 161 and e['a'] in frames:  # FRAME_END
            fr = frames[e['a']]
            fr['t1'] = t
            fr['dur_ms'] = (t - fr['t0']) / 1e6
            fr['shown'] = e['c']
            fr['still_anim'] = e['d']
        elif k in (162, 164, 166, 168, 170, 172, 174, 177, 179, 181, 183, 20, 80):
            # Begin span
            pair_k = k + 1
            span_starts[(e['tid'], pair_k)] = t
        elif k in (163, 165, 167, 169, 171, 173, 175, 178, 180, 182, 184, 21, 81):
            t_b = span_starts.pop((e['tid'], k), None)
            if t_b is not None and cur_fid in frames:
                dur_ms = (t - t_b) / 1e6
                fr = frames[cur_fid]
                fr['stages_ms'][e['kn']] += dur_ms
                if k == 163:  # PollEvents end
                    fr['ev_count'] = e['b']
                    fr['newest_ev_sdl_ts'] = e['c']
                    fr['ev_coalesced'] = e['d']
                    fr['poll_end_t'] = t
                elif k == 165:  # HandleEvents end
                    fr['rev1'] = e['c']
                    fr['dirty1'] = e['d']
                    fr['handle_end_t'] = t
                elif k == 167:
                    fr['hit_count'] = e['b']
                    fr['nodes_placed'] = e['d']
                elif k == 169:
                    fr['scope_count'] = e['b']
                elif k == 171:
                    fr['heap_reused'] = e['d']
                elif k == 175:
                    fr['amp']['nprims'] = e['a']
                    fr['amp']['atlas_bytes'] = e['b']
                    fr['amp']['sc_reused_prep'] = e['c']
                    fr['amp']['pr_reused_prep'] = e['d']
                elif k == 81:  # GfxWaitTimeline end
                    fr['gpu_waits'].append({'want': e['a'], 'dur_ms': e['c'] / 1e6, 't0': t_b, 't1': t})
        elif ph == 4 and cur_fid in frames:  # AX_DPH_COMPLETE
            fr = frames[cur_fid]
            dur_ms = e['a'] / 1e6
            fr['stages_ms'][e['kn']] += dur_ms
            if k in (128, 129, 130, 131, 132, 133, 134):
                fr['gcs'].append({'kind': e['kn'], 'dur_ms': dur_ms, 'b': e['b'], 'c': e['c'], 'd': e['d'], 't': t})
            elif k == 82:
                fr['acquires'].append({'dur_ms': dur_ms, 'w': e['b'], 'h': e['c'], 'ok': e['d']})
            elif k == 83:
                fr['uploads'].append({'dur_ms': dur_ms, 'bytes': e['b'], 'relocs': e['c'], 'kind': e['d']})
            elif k == 48:
                fr['ctrl_waits'].append({'dur_ms': dur_ms, 'pend': e['b'], 'woken': e['c']})
        elif k == 84 and e['c'] == 1 and cur_fid in frames:
            fr = frames[cur_fid]
            fr['submit_t'] = t
            fr['in_flight'] = e['b']
            if e['a'] in gpu_done:
                fr['gpu_done_t'] = gpu_done[e['a']]['t']
                fr['gpu_lat_ms'] = gpu_done[e['a']]['b'] / 1e6
        elif k == 185 and e['a'] in frames:
            frames[e['a']]['alloc'] = {'nursery_b': e['b'], 'old_alloc_b': e['c'], 'gc2_live_b': e['d']}
        elif k == 240 and e['a'] in frames:
            frames[e['a']]['amp'].update({'nodes_placed': e['b'], 'prims_reused': e['c'], 'hits_built': e['d']})
        elif k == 241 and e['a'] in frames:
            frames[e['a']]['amp'].update({'unique_blobs': e['b'], 'scopes_reused': e['c'], 'heap_reused': e['d']})
        elif k == 224 and e['a'] in frames:
            frames[e['a']]['traj'] = {
                't': t, 'ev_ts': e['b'],
                'ptr_x': (e['c'] >> 32) & 0xFFFFFFFF, 'ptr_y': e['c'] & 0xFFFFFFFF,
                'obj_x': (e['d'] >> 32) & 0xFFFFFFFF, 'obj_y': e['d'] & 0xFFFFFFFF,
            }
        elif k == 225 and e['a'] in frames:
            frames[e['a']]['cand'] = {
                'obj_w': (e['b'] >> 32) & 0xFFFFFFFF, 'obj_h': e['b'] & 0xFFFFFFFF,
                'dst_x': (e['c'] >> 32) & 0xFFFFFFFF, 'dst_y': e['c'] & 0xFFFFFFFF,
                'cand_w': (e['d'] >> 32) & 0xFFFFFFFF, 'cand_h': e['d'] & 0xFFFFFFFF,
            }

    # Filter frames in active window
    all_frames = [frames[k] for k in sorted(frames)]
    active_frames = [fr for fr in all_frames if in_active(fr['t0']) or in_active(fr['t1'])]
    shown_frames = [fr for fr in active_frames if fr['shown']]

    # Frame intervals (using submit_t and gpu_done_t when available)
    budget_120 = 1000.0 / refresh_hz
    budget_60 = 1000.0 / 60.0
    sub_intervals: list[float] = []
    done_intervals: list[float] = []
    for i in range(1, len(shown_frames)):
        a, b = shown_frames[i - 1], shown_frames[i]
        if a['submit_t'] and b['submit_t']:
            sub_intervals.append((b['submit_t'] - a['submit_t']) / 1e6)
        elif a['t1'] and b['t1']:
            sub_intervals.append((b['t1'] - a['t1']) / 1e6)
        if a['gpu_done_t'] and b['gpu_done_t']:
            done_intervals.append((b['gpu_done_t'] - a['gpu_done_t']) / 1e6)

    intervals_for_pacing = done_intervals if len(done_intervals) >= 2 else sub_intervals
    missed_120 = sum(1 for dt in intervals_for_pacing if dt > budget_120 * 1.15)
    missed_60 = sum(1 for dt in intervals_for_pacing if dt > budget_60 * 1.15)
    max_consec_120 = 0
    cur_c = 0
    for dt in intervals_for_pacing:
        if dt > budget_120 * 1.15:
            cur_c += 1
            max_consec_120 = max(max_consec_120, cur_c)
        else:
            cur_c = 0

    unchanged_revs = 0
    for i in range(1, len(shown_frames)):
        if shown_frames[i]['rev1'] == shown_frames[i - 1]['rev1']:
            unchanged_revs += 1

    # Input latency breakdown (from newest_ev_sdl_ts in shown frames)
    lat_arr_to_poll: list[float] = []
    lat_poll_to_handle: list[float] = []
    lat_handle_to_submit: list[float] = []
    lat_submit_to_gpu: list[float] = []
    lat_total_to_submit: list[float] = []
    lat_total_to_gpu: list[float] = []

    for fr in shown_frames:
        ev_sdl = fr.get('newest_ev_sdl_ts', 0)
        if ev_sdl and clock_off:
            ev_mono = ev_sdl + clock_off
            if fr.get('poll_end_t', 0) >= ev_mono:
                lat_arr_to_poll.append((fr['poll_end_t'] - ev_mono) / 1e6)
            if fr.get('handle_end_t', 0) >= fr.get('poll_end_t', 0) > 0:
                lat_poll_to_handle.append((fr['handle_end_t'] - fr['poll_end_t']) / 1e6)
            if fr.get('submit_t', 0) >= fr.get('handle_end_t', 0) > 0:
                lat_handle_to_submit.append((fr['submit_t'] - fr['handle_end_t']) / 1e6)
            if fr.get('submit_t', 0) >= ev_mono and (fr['submit_t'] - ev_mono) < 2_000_000_000:
                lat_total_to_submit.append((fr['submit_t'] - ev_mono) / 1e6)
            if fr.get('gpu_done_t', 0) >= ev_mono and (fr['gpu_done_t'] - ev_mono) < 2_000_000_000:
                lat_total_to_gpu.append((fr['gpu_done_t'] - ev_mono) / 1e6)
        if fr.get('gpu_lat_ms', 0) > 0:
            lat_submit_to_gpu.append(fr['gpu_lat_ms'])

    # Stage breakdown across shown frames
    stage_names = [
        'PollEvents', 'InputWait', 'HandleEvents', 'EnsurePaneLayout',
        'FigmaDrawLive', 'FigmaDrawReflected', 'FigmaDrawOverlay',
        'BuildGpuScopes', 'PresentGpuScopes', 'UploadPrepare',
        'GfxWaitTimeline', 'GfxAcquire', 'GfxUpload', 'GfxEndCommands',
        'GfxReadback', 'ForceAndGC', 'GC1_minor', 'GC1_manual',
        'GC_old_P1', 'GC_old_P2', 'GC2_P1', 'GC2_P2',
        'er_controller_wait', 'run_on_os_main', 'FontShape',
    ]
    stages_summary: dict[str, Any] = {}
    for sn in stage_names:
        vals = [fr['stages_ms'].get(sn, 0.0) for fr in shown_frames]
        nz = [v for v in vals if v > 0.0]
        if nz:
            stages_summary[sn] = {
                'all_frames': summarize(vals),
                'nonzero_only': summarize(nz),
                'total_ms': round(sum(nz), 3),
            }

    # Global GC summary (across active window, even on background threads)
    gc_by_kind: dict[str, list[float]] = defaultdict(list)
    gc_promo_mb: list[float] = []
    for e in events:
        if e['cat'] == 'gc' and e['ph'] == 4 and in_active(e['t']):
            gc_by_kind[e['kn']].append(e['a'] / 1e6)
            if e['k'] == 128:
                gc_promo_mb.append(e['c'] / (1024 * 1024))

    # Throughput
    ev_processed = sum(fr['ev_count'] for fr in active_frames)
    ev_coalesced = sum(fr.get('ev_coalesced', 0) for fr in active_frames)
    max_batch = max((fr['ev_count'] + fr.get('ev_coalesced', 0) for fr in active_frames), default=0)
    rev_changes = sum(1 for fr in active_frames if fr['rev1'] != fr['rev0'])
    upload_bytes = [sum(u['bytes'] for u in fr['uploads']) for fr in shown_frames]
    in_flights = [fr['in_flight'] for fr in shown_frames if fr['in_flight'] > 0]

    # Representative causal frames: median, p95, p99, worst (by frame dur_ms among shown_frames)
    causal_frames: dict[str, Any] = {}
    if shown_frames:
        by_dur = sorted(shown_frames, key=lambda fr: fr.get('dur_ms', 0.0))
        picks = {
            'median': by_dur[len(by_dur) // 2],
            'p95': by_dur[min(len(by_dur) - 1, int((len(by_dur) - 1) * 0.95))],
            'p99': by_dur[min(len(by_dur) - 1, int((len(by_dur) - 1) * 0.99))],
            'worst': by_dur[-1],
        }
        for label, fr in picks.items():
            idx = shown_frames.index(fr)
            prev_sub = shown_frames[idx - 1]['submit_t'] if idx > 0 else 0
            interval_ms = (fr['submit_t'] - prev_sub) / 1e6 if (prev_sub and fr['submit_t']) else 0.0
            causal_frames[label] = {
                'fid': fr['fid'],
                'serial': fr['serial'],
                'dur_ms': round(fr.get('dur_ms', 0.0), 3),
                'interval_from_prev_ms': round(interval_ms, 3),
                'ev_count': fr['ev_count'],
                'rev_before': fr['rev0'],
                'rev_after': fr['rev1'],
                'gpu_lat_ms': round(fr.get('gpu_lat_ms', 0.0), 3),
                'in_flight': fr['in_flight'],
                'heap_reused': fr['heap_reused'],
                'stages_ms': {k: round(v, 3) for k, v in sorted(fr['stages_ms'].items(), key=lambda kv: -kv[1]) if v > 0.005},
                'gcs': fr['gcs'],
                'gpu_waits': fr['gpu_waits'],
                'uploads': fr['uploads'],
                'ctrl_waits': fr['ctrl_waits'],
                'amp': fr['amp'],
                'alloc': fr['alloc'],
            }

    # Visual trajectory series
    traj_points = []
    for fr in shown_frames:
        if fr.get('traj'):
            trj = fr['traj']
            cnd = fr.get('cand') or {}
            traj_points.append({
                't_ms': round((fr['t0'] - t_active_lo) / 1e6, 3),
                'submit_ms': round(((fr['submit_t'] or fr['t1']) - t_active_lo) / 1e6, 3),
                'gpu_done_ms': round(((fr['gpu_done_t'] or fr['t1']) - t_active_lo) / 1e6, 3),
                'fid': fr['fid'],
                'ev_count': fr['ev_count'],
                'ptr_x': trj['ptr_x'], 'ptr_y': trj['ptr_y'],
                'obj_x': trj['obj_x'], 'obj_y': trj['obj_y'],
                'obj_w': cnd.get('obj_w', 0), 'obj_h': cnd.get('obj_h', 0),
                'cand_w': cnd.get('cand_w', 0), 'cand_h': cnd.get('cand_h', 0),
            })

    return {
        'trace': str(jsonl_path),
        'active_dur_s': round(active_dur_s, 3),
        'refresh_hz': refresh_hz,
        'budget_ms': round(budget_120, 3),
        'replay_pushes': len(replay_pushes),
        'push_jitter_ms': summarize(push_jitter_ms),
        'sdl_rx_lat_ms': summarize(sdl_rx_lat_ms),
        'frames_total': len(all_frames),
        'frames_active': len(active_frames),
        'frames_shown': len(shown_frames),
        'fps_shown': round(len(shown_frames) / active_dur_s, 2),
        'frame_cpu_dur_ms': summarize([fr.get('dur_ms', 0.0) for fr in shown_frames]),
        'frame_interval_submit_ms': summarize(sub_intervals),
        'frame_interval_gpu_done_ms': summarize(done_intervals),
        'missed_120hz': missed_120,
        'missed_120hz_pct': round(100.0 * missed_120 / max(1, len(intervals_for_pacing)), 1),
        'missed_60hz': missed_60,
        'missed_60hz_pct': round(100.0 * missed_60 / max(1, len(intervals_for_pacing)), 1),
        'max_consec_missed_120hz': max_consec_120,
        'unchanged_rev_presents': unchanged_revs,
        'in_flight': summarize([float(x) for x in in_flights]),
        'input_latency': {
            'arrival_to_poll_ms': summarize(lat_arr_to_poll),
            'poll_to_handle_ms': summarize(lat_poll_to_handle),
            'handle_to_submit_ms': summarize(lat_handle_to_submit),
            'submit_to_gpu_done_ms': summarize(lat_submit_to_gpu),
            'total_input_to_submit_ms': summarize(lat_total_to_submit),
            'total_input_to_gpu_done_ms': summarize(lat_total_to_gpu),
        },
        'throughput': {
            'events_injected_per_s': round(len(replay_pushes) / active_dur_s, 1),
            'events_received_total': ev_processed + ev_coalesced,
            'events_coalesced_total': ev_coalesced,
            'events_processed_per_s': round(ev_processed / active_dur_s, 1),
            'events_processed_total': ev_processed,
            'max_events_per_frame_batch': max_batch,
            'avg_events_per_shown_frame': round(ev_processed / max(1, len(shown_frames)), 2),
            'state_transitions_per_s': round(rev_changes / active_dur_s, 1),
            'upload_bytes_per_frame': summarize([float(x) for x in upload_bytes]),
        },
        'stages': stages_summary,
        'gc': {k: summarize(v) for k, v in gc_by_kind.items()},
        'gc_minor_promo_mb': summarize(gc_promo_mb),
        'causal_frames': causal_frames,
        'traj_count': len(traj_points),
        'traj_sample': traj_points[:200],
    }


def run_replay_scenario(wisp: Path, work_dir: Path, name: str, csv_path: Path,
                        out_dir: Path, level: int = 1, exp: str = '',
                        trace: bool = True, signpost: bool = False) -> dict[str, Any]:
    prefix = out_dir / name
    env = {
        'SHRINE_REPLAY': str(csv_path),
        'SHRINE_REPLAY_WARMUP_MS': '300',
    }
    if trace:
        env['SHRINE_DIAG_TRACE'] = str(prefix)
        env['SHRINE_DIAG_LEVEL'] = str(level)
    if exp:
        env['SHRINE_DIAG_EXP'] = exp
    if signpost:
        env['SHRINE_DIAG_SIGNPOST'] = '1'
    rc, log, wall, cpu = run_foil_fn(wisp, work_dir, 'launch_desktop_figma', gui=True, extra_env=env, timeout=60)
    res: dict[str, Any] = {
        'name': name, 'rc': rc, 'wall_s': round(wall, 3), 'cpu_s': round(cpu, 3),
        'level': level, 'exp': exp, 'traced': trace, 'wisp': str(wisp),
    }
    jsonl = Path(f'{prefix}.events.jsonl')
    if trace and jsonl.exists():
        res['analysis'] = analyze_trace(jsonl)
    else:
        res['log_tail'] = log.splitlines()[-10:]
    return res


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument('--wisp', type=Path, default=DEFAULT_WISP)
    ap.add_argument('--out', type=Path, default=OUT_BASE)
    ap.add_argument('--only', type=str, default='', help='Comma-separated groups: coords,modes,rates,scenarios,experiments,scaling')
    args = ap.parse_args()

    only = set(x.strip() for x in args.only.split(',') if x.strip()) if args.only else {
        'coords', 'modes', 'rates', 'scenarios', 'experiments', 'scaling'
    }
    args.out.mkdir(parents=True, exist_ok=True)
    work_dir = args.out / 'work'
    traj_dir = args.out / 'trajectories'
    traces_dir = args.out / 'traces'
    traces_dir.mkdir(parents=True, exist_ok=True)

    print(f'[diag_bench] Preparing compiled snap with {args.wisp}...', flush=True)
    prepare_runner_snap(args.wisp, work_dir)

    coords_file = args.out / 'hit_coords.json'
    if 'coords' in only or not coords_file.exists():
        print('[diag_bench] Extracting exact screen hit coordinates...', flush=True)
        rc, out_s, wall, _ = run_foil_fn(args.wisp, work_dir, 'print_hit_coords', gui=False)
        assert rc == 0, f'print_hit_coords failed:\n{out_s[-1000:]}'
        hits = parse_hit_coords(out_s)
        coords_file.write_text(json.dumps(hits, indent=2))
        print(f'[diag_bench] Found {len(hits)} hit regions in {wall:.2f}s', flush=True)
    else:
        hits = json.loads(coords_file.read_text())

    trajs = build_all_trajectories(hits, traj_dir)
    results_file = args.out / 'results.json'
    all_res: dict[str, Any] = json.loads(results_file.read_text()) if results_file.exists() else {}

    def save() -> None:
        results_file.write_text(json.dumps(all_res, indent=2))

    # 1. Modes C0 / C1 / C2 / D / E
    if 'modes' in only:
        print('[diag_bench] === Running Modes C0, C1, C2, D, E ===', flush=True)
        modes: dict[str, Any] = {}
        div120 = trajs['07_divider_resize_120hz']
        modes['C0_uninstrumented'] = run_replay_scenario(args.wisp, work_dir, 'mode_C0', div120, traces_dir, trace=False)
        modes['C1_level1_trace'] = run_replay_scenario(args.wisp, work_dir, 'mode_C1', div120, traces_dir, level=1, trace=True)
        modes['C2_level2_trace'] = run_replay_scenario(args.wisp, work_dir, 'mode_C2', div120, traces_dir, level=2, trace=True)
        modes['D_replay_with_capture'] = run_replay_scenario(args.wisp, work_dir, 'mode_D', div120, traces_dir, level=1, exp='capture_mode_d', trace=True)
        rc, out_e, wall_e, cpu_e = run_foil_fn(args.wisp, work_dir, 'bench_mode_e', gui=False)
        # Measure PNG zlib encode cost for 1280x800 RGBA frame
        fake_rgba = bytes(1280 * 800 * 4)
        tp0 = time.monotonic()
        for _ in range(5):
            _ = zlib.compress(fake_rgba, 6)
        png_zlib_ms = (time.monotonic() - tp0) * 1000.0 / 5.0
        modes['E_automation_harness'] = {
            'rc': rc, 'wall_s': round(wall_e, 3), 'cpu_s': round(cpu_e, 3),
            'png_zlib_1280x800_ms': round(png_zlib_ms, 2),
            'output': [l for l in out_e.splitlines() if 'MODE_E' in l],
        }
        all_res['modes'] = modes
        save()
        for k, v in modes.items():
            a = v.get('analysis', {})
            print(f'  {k:24s} wall={v.get("wall_s")}s cpu={v.get("cpu_s")}s fps={a.get("fps_shown","-")} p50_int={a.get("frame_interval_submit_ms",{}).get("p50","-")}ms', flush=True)

    # 2. Input Rate Sweep (60, 120, 240, 1000 Hz)
    if 'rates' in only:
        print('[diag_bench] === Running Input Rate Sweep (60, 120, 240, 1000 Hz) ===', flush=True)
        rates: dict[str, Any] = {}
        for hz in (60, 120, 240, 1000):
            key = f'07_divider_resize_{hz}hz'
            r = run_replay_scenario(args.wisp, work_dir, f'rate_{hz}hz', trajs[key], traces_dir, level=2, trace=True)
            rates[f'{hz}hz'] = r
            a = r.get('analysis', {})
            print(f'  {hz:4d}Hz: pushes={a.get("replay_pushes")} fps={a.get("fps_shown")} p50_lat={a.get("input_latency",{}).get("total_input_to_gpu_done_ms",{}).get("p50")}ms p95_int={a.get("frame_interval_submit_ms",{}).get("p95")}ms max_batch={a.get("throughput",{}).get("max_events_per_frame_batch")}', flush=True)
        all_res['rates'] = rates
        save()

    # 3. All 13 Representative Scenarios (Level 2)
    if 'scenarios' in only:
        print('[diag_bench] === Running All 13 Representative Scenarios ===', flush=True)
        scens: dict[str, Any] = {}
        scen_keys = [
            '01_idle', '02_ptr_move_120hz', '03_hover_controls', '04_canvas_pan',
            '05_canvas_zoom', '06_artboard_move', '07_divider_resize_120hz',
            '08_autolayout_reorder', '09_text_frame_resize', '10_inspector_scrub',
            '11_reflected_meta_drag', '12_text_input', '13_undo_redo',
        ]
        for sk in scen_keys:
            r = run_replay_scenario(args.wisp, work_dir, f'scen_{sk}', trajs[sk], traces_dir, level=2, trace=True)
            scens[sk] = r
            a = r.get('analysis', {})
            print(f'  {sk:25s} shown={a.get("frames_shown",0):3d} fps={a.get("fps_shown",0):5.1f} p50={a.get("frame_cpu_dur_ms",{}).get("p50",0):5.2f}ms p95={a.get("frame_cpu_dur_ms",{}).get("p95",0):5.2f}ms max={a.get("frame_cpu_dur_ms",{}).get("max",0):6.2f}ms miss120={a.get("missed_120hz_pct",0):5.1f}%', flush=True)
        all_res['scenarios'] = scens
        save()

    # 4. Controlled Isolation Experiments
    if 'experiments' in only:
        print('[diag_bench] === Running Controlled Isolation Experiments ===', flush=True)
        exps: dict[str, Any] = {}
        div120 = trajs['07_divider_resize_120hz']
        for ename, eflag in [
            ('exp_baseline', ''),
            ('exp_no_present', 'no_present'),
            ('exp_static_scene', 'static_scene'),
            ('exp_state_only', 'state_only'),
            ('exp_unreflected', 'unreflected'),
            ('exp_text_free', 'text_free'),
        ]:
            r = run_replay_scenario(args.wisp, work_dir, ename, div120, traces_dir, level=2, exp=eflag, trace=True)
            exps[ename] = r
            a = r.get('analysis', {})
            print(f'  {ename:18s} shown={a.get("frames_shown",0):3d} fps={a.get("fps_shown",0):5.1f} p50_cpu={a.get("frame_cpu_dur_ms",{}).get("p50",0):5.2f}ms p95_int={a.get("frame_interval_submit_ms",{}).get("p95",0):5.2f}ms', flush=True)
        all_res['experiments'] = exps
        save()

    # 5. Document Scaling (10, 100, 1000, 3000, 10000 nodes — run individually so quadratic O(N^2) blowup at 10k is cleanly bounded)
    if 'scaling' in only:
        print('[diag_bench] === Running Document Scaling (10, 100, 1000, 3000, 10000 nodes) ===', flush=True)
        lines: list[str] = []
        details: dict[str, Any] = {}
        for fn, n_val, tout in [
            ('bench_scale_10', 10, 60),
            ('bench_scale_100', 100, 60),
            ('bench_scale_1000', 1000, 90),
            ('bench_scale_3000', 3000, 90),
            ('bench_scale_10000', 10000, 120),
        ]:
            try:
                rc, out_sc, wall_sc, cpu_sc = run_foil_fn(args.wisp, work_dir, fn, gui=False, timeout=tout)
                matched = [l for l in out_sc.splitlines() if 'SCALE ' in l]
                lines.extend(matched)
                details[str(n_val)] = {'rc': rc, 'wall_s': round(wall_sc, 3), 'cpu_s': round(cpu_sc, 3), 'lines': matched}
                print(f'  n={n_val:5d}: wall={wall_sc:.2f}s cpu={cpu_sc:.2f}s -> {matched[0] if matched else "NO LINE"}', flush=True)
            except subprocess.TimeoutExpired:
                details[str(n_val)] = {'rc': -1, 'timeout_s': tout, 'status': f'TIMEOUT >{tout}s (O(N^2) summary_cache blowup)'}
                print(f'  n={n_val:5d}: TIMEOUT >{tout}s (O(N^2) summary_cache blowup)', flush=True)
        all_res['scaling'] = {'lines': lines, 'details': details}
        save()

    # 6. Debug vs Release vs Profile vs PGO Build Comparison
    if 'builds' in only:
        print('[diag_bench] === Running Debug vs Release vs Profile vs PGO Build Comparison ===', flush=True)
        builds: dict[str, Any] = {}
        div120 = trajs['07_divider_resize_120hz']
        for bname, bwisp, do_trace in [
            ('release_sljit', DEFAULT_WISP, True),
            ('profile_sljit', PROFILE_WISP, True),
            ('debug_no_sljit', DEBUG_WISP, True),
            ('pgo_sljit_stock', PGO_WISP, False),
        ]:
            if not bwisp.exists():
                continue
            bwork = args.out / f'work_{bname}'
            prepare_runner_snap(bwisp, bwork)
            if do_trace:
                r = run_replay_scenario(bwisp, bwork, f'build_{bname}', div120, traces_dir, level=1, trace=True)
            else:
                # Stock PGO wisp has no SHRINE_REPLAY; compare bench_mode_e CPU step timings
                rc, out_b, wall_b, cpu_b = run_foil_fn(bwisp, bwork, 'bench_mode_e', gui=False)
                r = {'name': bname, 'rc': rc, 'wall_s': round(wall_b, 3), 'cpu_s': round(cpu_b, 3),
                     'output': [l for l in out_b.splitlines() if 'MODE_E' in l]}
            builds[bname] = r
            a = r.get('analysis', {})
            print(f'  {bname:18s} wall={r.get("wall_s")}s cpu={r.get("cpu_s")}s fps={a.get("fps_shown","-")} p50={a.get("frame_cpu_dur_ms",{}).get("p50","-")}ms', flush=True)
        all_res['builds'] = builds
        save()

    print(f'[diag_bench] Done! Results saved to {results_file}', flush=True)


if __name__ == '__main__':
    main()

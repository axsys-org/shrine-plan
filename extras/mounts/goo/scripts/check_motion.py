"""Check a Petafab submission trace against the pinned cubic transition and Shrine layout."""
import argparse
import csv
import json
import math
from pathlib import Path


def verify(trace, layout, duration_ns=100_000_000):
    oracle = json.loads(layout.read_text())
    wrapped, unwrapped = oracle
    gap = 16.0  # CSS gap of the tested Shrine column
    segments = {}
    worst_geometry = 0.0
    worst_curve = 0.0
    worst_jump = 0.0
    samples = []
    interruptions = []
    frames = list(csv.DictReader(trace.read_text().splitlines()))

    def check(actual, expected, name, tolerance=0.003):
        difference = abs(actual - expected)
        if not math.isfinite(difference) or difference > tolerance:
            raise ValueError(f"frame {frame}: {name} {actual} vs {expected} (tol {tolerance})")
        return difference

    def edge_at(segment, now):
        start, low, high = segment
        fraction = min(1.0, max(0.0, (now - start) / duration_ns))
        return high + (low - high) * (1 - fraction) ** 3

    prev_edit = -1
    previous_time = -1
    previous_edge = None
    per_edit = {}
    for raw in frames:
        frame, edit, now = (int(raw[k]) for k in ('frame', 'edit', 'time_ns'))
        if now < previous_time or edit < prev_edit or edit > prev_edit + 1:
            raise ValueError(f"frame {frame}: non-monotonic time or edit sequence")
        previous_time = now
        reference = wrapped if edit % 2 else unwrapped
        target = float(raw['target_edge'])
        edge = float(raw['edge'])
        first = float(raw['first_y'])
        last = float(raw['last_y'])
        check(target, reference['first_y'] - gap, 'target edge')
        check(float(raw['parent_height']), reference['parent_height'], 'target parent height')
        worst_geometry = max(worst_geometry,
                             check(first, edge + gap, 'shared gap'),
                             check(last, first + reference['last_y'] - reference['first_y'], 'last sibling'))
        if int(raw['retarget']):
            if edit in segments or edit == 0:
                raise ValueError(f"unexpected retarget at edit {edit}")
            start_edge = float(raw['start_edge'])
            before = float(raw['before_edge'])
            previous = segments.get(edit - 1)
            expected = edge_at(previous, now) if previous else unwrapped['first_y'] - gap
            worst_curve = max(worst_curve, check(before, expected, 'outgoing transition at reversal'))
            worst_jump = max(worst_jump, check(start_edge, before, 'retarget continuity'))
            segments[edit] = (now, start_edge, target)
            if previous and now < previous[0] + duration_ns:
                if not previous[1] < before < previous[2]:
                    raise ValueError(f"edit {edit} did not interrupt a moving wrap")
                interruptions.append({'edit': edit, 'after_ms': (now - previous[0]) / 1e6, 'edge': before})
        if edit:
            expected = edge_at(segments[edit], now)
            worst_curve = max(worst_curve, check(edge, expected, 'sampled curve'))
            if edit == prev_edit:
                if (edge - previous_edge) * (1 if edit % 2 else -1) < -0.0005:
                    raise ValueError(f"frame {frame}: wrong direction")
            if int(raw['sample_ns']) > 0:
                samples.append(int(raw['sample_ns']))
        if int(raw['active']) == 0:
            check(edge, target, 'settled edge')
            check(first, reference['first_y'], 'settled first row')
            check(last, reference['last_y'], 'settled last row')
        per_edit[edit] = {'frames': 1 + per_edit.get(edit, {}).get('frames', 0),
                          'settled': int(raw['active']) == 0}
        previous_edge = edge
        prev_edit = edit

    if not per_edit.get(1, {}).get('settled') or not per_edit.get(2, {}).get('settled'):
        raise ValueError("the first wrap and unwrap must finish")
    if not interruptions or [event['edit'] for event in interruptions] != list(range(4, prev_edit + 1, 2)):
        raise ValueError("every following Backspace must interrupt a running wrap")
    if prev_edit % 2 or not per_edit[prev_edit]['settled'] or min(p['frames'] for p in per_edit.values()) < 2:
        raise ValueError("missing visible movement or final unwrapped frame")
    if not samples:
        raise ValueError("no live samples recorded")
    samples.sort()
    def quantile(q):
        return samples[math.ceil(q * len(samples)) - 1] / 1000
    return dict(submitted_frames=len(frames), edits=prev_edit, siblings=unwrapped['rows'],
                interruptions=interruptions, worst_jump_css_px=worst_jump,
                worst_curve_error_css_px=worst_curve, worst_geometry_error_css_px=worst_geometry,
                final=unwrapped, sampled_frames=len(samples),
                sample_p50_us=quantile(.5), sample_p95_us=quantile(.95), sample_p99_us=quantile(.99))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('trace', type=Path)
    parser.add_argument('oracle', type=Path)
    args = parser.parse_args()
    print(json.dumps(verify(args.trace, args.oracle), indent=2))

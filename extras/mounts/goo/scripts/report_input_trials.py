"""Summarize repeated Petafab input-to-visible-change trials on a private seat."""
import argparse
import json
import math
from pathlib import Path
from statistics import median


def ranked(ordered, p):
    """Nearest rank on a nonempty sorted sequence, as in profiler/summary."""
    return ordered[(len(ordered) * p - 1) // 100]


def quantiles(values, points=(50, 95, 99)):
    ordered = sorted(values)
    return {f'p{p}': ranked(ordered, p) for p in points}


def latency_ms(values):
    # Text and selection reports use the midpoint median for even counts.
    ordered = sorted(values)
    return dict(p50Ms=round(median(ordered), 3), p95Ms=round(ranked(ordered, 95), 3))


def distribution(trials):
    def p95_ms(samples):
        return round(ranked(sorted(samples), 95) / 1000, 3)
    pooled = [sample for trial in trials for sample in trial]
    return dict(samples=len(pooled), pooled_p95_ms=p95_ms(pooled),
                trial_p95_ms=[p95_ms(trial) for trial in trials])


def summarize(directories, actions, capture='capture'):
    setup = None
    timings = {action: [] for action in actions}
    for directory in directories:
        data = json.loads((directory / f'petafab-{capture}.json').read_text())
        unit = 'steps' if 'steps' in data else 'pairs'
        window = data['window']
        current = dict(endpoint=data['endpoint'], output=data['output'], region=data['region'],
                       fullscreen_rect=window['rect'], drm_devices=window['drm_devices'],
                       vk_driver_files=data['vk_driver_files'],
                       **{f'{unit}_per_trial': data[unit], f'warmup_{unit}_per_trial': data[f'warmup_{unit}']})
        if setup is None:
            setup = current
        if setup != current or not window['drm_devices'] or not window['fullscreen']:
            raise ValueError(f'{directory}: benchmark setup differs or is incomplete')
        for action in actions:
            samples = data[action]['samples_us']
            if len(samples) != data[unit] or not samples or not all(math.isfinite(s) and s > 0 for s in samples):
                raise ValueError(f'{directory}/{action}: incomplete timing series')
            timings[action].append(samples)
    return dict(**setup, trials=[d.name for d in directories],
                timings={action: distribution(runs) for action, runs in timings.items()})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('trials', type=Path, nargs='+')
    parser.add_argument('--toggle', action='store_true', help='summarize checkbox Space on/off captures')
    args = parser.parse_args()
    actions = ('check', 'uncheck') if args.toggle else ('insert', 'backspace')
    print(json.dumps(summarize(args.trials, actions), indent=2))

"""Summarize matched Petafab and GPUI Kit headless compositor captures."""
import argparse
import json
import math
from pathlib import Path


HOSTS = ('petafab', 'gpui-kit')
ACTIONS = ('insert', 'backspace')


def p95_ms(samples):
    return round(sorted(samples)[math.ceil(.95 * len(samples)) - 1] / 1000, 3)


def setup(run):
    window = run['window']
    unit = 'steps' if 'steps' in run else 'pairs'
    return (run['endpoint'], run['output'], run['region'][2:], window['rect'], window['fullscreen'],
            window['drm_devices'], run['vk_driver_files'], run[unit], run['warmup_'+unit])


def compare(directories, actions=ACTIONS, capture='capture'):
    baseline = None
    regions = {}
    timings = {h: {a: [] for a in actions} for h in HOSTS}
    for directory in directories:
        for host in HOSTS:
            data = json.loads((directory / f'{host}-{capture}.json').read_text())
            if baseline is None:
                baseline = setup(data)
            if baseline != setup(data) or not data['window']['drm_devices'] or not data['window']['fullscreen']:
                raise ValueError(f'{directory}/{host}: benchmark setup differs or is incomplete')
            if regions.setdefault(host, data['region']) != data['region']:
                raise ValueError(f'{directory}/{host}: capture region moved between trials')
            for action in actions:
                samples = data[action]['samples_us']
                if len(samples) != baseline[7] or not samples or not all(math.isfinite(s) and s > 0 for s in samples):
                    raise ValueError(f'{directory}/{host}/{action}: incomplete timing series')
                timings[host][action].append(samples)
    result = {}
    for host, actions in timings.items():
        result[host] = {}
        for action, trials in actions.items():
            pooled = [sample for trial in trials for sample in trial]
            result[host][action] = dict(samples=len(pooled), pooled_p95_ms=p95_ms(pooled),
                                        trial_p95_ms=[p95_ms(trial) for trial in trials])
    unit = 'steps' if 'steps' in data else 'pairs'
    return dict(endpoint=baseline[0], output=baseline[1], capture_regions=regions,
                fullscreen_rect=baseline[3], drm_devices=baseline[5], vk_driver_files=baseline[6],
                trials=[d.name for d in directories], hosts=result,
                **{unit+'_per_trial': baseline[7], 'warmup_'+unit+'_per_trial': baseline[8]})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('trials', type=Path, nargs='+')
    parser.add_argument('--toggle', action='store_true', help='compare checkbox Space on/off captures')
    args = parser.parse_args()
    print(json.dumps(compare(args.trials, ('check','uncheck') if args.toggle else ACTIONS), indent=2))

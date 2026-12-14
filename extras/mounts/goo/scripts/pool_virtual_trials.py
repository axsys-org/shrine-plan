"""Pool raw virtual-pane samples with equal front/middle weighting at each size."""
import argparse
import json
from pathlib import Path

from compare_input_trials import HOSTS, compare, p95_ms


def pool(directory, by_depth):
    depths = ('front', 'middle')
    workloads = ('revisited', 'down', 'up', 'firstVisit')
    fresh_steps = min(8, *(group['firstVisit']['steps_per_trial']
                           for groups in by_depth.values() for group in groups.values()))
    common = {}
    results = {}
    origins = []

    def require_same(key, value):
        if common.setdefault(key, value) != value:
            raise ValueError(f'Mismatched benchmark {key}')

    for count_key, groups in by_depth.items():
        count = int(count_key)
        if set(groups) != set(depths):
            raise ValueError(f'{count} needs both a front and a middle run')
        names = groups['front']['revisited']['trials']
        if names != [f'trial-{i+1}' for i in range(len(names))] or not names:
            raise ValueError(f'Invalid trials for {count}')
        require_same('trials', names)
        samples = {host: {w: [[] for _ in names] for w in workloads} for host in HOSTS}

        for depth in depths:
            folders = [directory / count_key / depth / name for name in names]
            for folder in folders:
                audit = folder / 'origin.json'
                origins.append(json.loads(audit.read_text()) if audit.exists() else None)
            for workload, actions, capture in (('revisited', ('down', 'up'), 'capture'),
                                                ('firstVisit', ('forward',), 'forward')):
                summary = groups[depth][workload]
                if summary != compare(folders, actions, capture):
                    raise ValueError(f'{count}/{depth}/{workload}: raw captures disagree with validated summary')
                for key in ('endpoint', 'output', 'fullscreen_rect', 'drm_devices', 'vk_driver_files'):
                    require_same(key, summary[key])
                region = summary['capture_regions']['petafab']
                if region != summary['capture_regions']['gpui-kit']:
                    raise ValueError(f'{count}/{depth}: two different capture regions')
                require_same(workload + '_region', region)
                if workload == 'revisited':
                    require_same('pairs_per_depth_trial', summary['pairs_per_trial'])
                    require_same('warmup_pairs', summary['warmup_pairs_per_trial'])
                else:
                    require_same('warmup_forward_steps', summary['warmup_steps_per_trial'])
                    start = 0 if depth == 'front' else count // 2
                    if summary['steps_per_trial'] != min(16, (count - start) // 5 - 2):
                        raise ValueError(f'{count}/{depth}: incomplete forward walk')
                for trial, folder in enumerate(folders):
                    for host in HOSTS:
                        raw = json.loads((folder / f'{host}-{capture}.json').read_text())
                        for action in actions:
                            values = raw[action]['samples_us']
                            dest = samples[host]
                            if action == 'forward':
                                dest['firstVisit'][trial].extend(values[:fresh_steps])
                            else:
                                dest[action][trial].extend(values)
                                dest['revisited'][trial].extend(values)
        results[count_key] = {}
        for host in HOSTS:
            result = {}
            for workload in workloads:
                trials = samples[host][workload]
                all_samples = [sample for trial in trials for sample in trial]
                result[workload] = dict(samples=len(all_samples), pooled_p95_ms=p95_ms(all_samples),
                                        trial_p95_ms=[p95_ms(trial) for trial in trials])
            results[count_key][host] = result

    if common['output'] != dict(width=640, height=760, refresh=240000):
        raise ValueError('Expected the 640×760 240 Hz headless output')
    if any(o is not None for o in origins):
        if any(not o or not o['bootstrap'] or o['blockedRequests'] for o in origins):
            raise ValueError('Incomplete origin audit or a remote fallback in a measured session')
        pins = {o['bootstrap'][0].get('recipePin') for o in origins}
        if len(pins) != 1 or None in pins:
            raise ValueError('Measured sessions did not receive one immutable recipe pin')
        common['originAudit'] = dict(petafabSessions=len(origins),
                                     bootstrapRequests=sum(len(o['bootstrap']) for o in origins),
                                     scrollRequests=0, recipePin=pins.pop())
    return dict(setup=common,
                fixture=dict(source='virtual-ledger', reference='GPUI Kit v_virtual_list', row_pitch_px=48,
                             viewport_height_px=240, start_indices=['0', 'count // 2'], rows_per_page=5,
                             fresh_forward_steps_per_depth_trial=fresh_steps,
                             quantile='nearest rank of raw samples, then convert microseconds to milliseconds'),
                sizes=results)


def save(directory, by_depth):
    result = pool(directory, by_depth)
    output = directory / 'pooled.json'
    output.write_text(json.dumps(result, indent=2) + '\n')
    return output


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path, help='completed sweep containing comparison.json and raw trials')
    directory = parser.parse_args().directory
    print(save(directory, json.loads((directory / 'comparison.json').read_text())))

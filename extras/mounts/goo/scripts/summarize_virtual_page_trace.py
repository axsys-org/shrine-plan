"""Join fresh ledger Page Downs across the probe, native renderer, workspace and compositor."""
import argparse
from collections import Counter, defaultdict
import json
from math import ceil
from pathlib import Path


def require(value, message):
    if not value:
        raise ValueError(message)


def records(path):
    with path.open() as stream:
        return [json.loads(line) for line in stream if line.strip()]


def indexed(rows, key):
    result = {}
    for row in rows:
        ident = row[key]
        require(ident not in result, f'Duplicate {key}: {ident}')
        result[ident] = row
    return result


def check_order(stamps, where):
    for (a, before), (b, after) in zip(stamps, stamps[1:]):
        require(before > 0 and after >= before, f'{where}: {b}={after} precedes {a}={before}')


def phases(stamps):
    check_order(stamps, 'phase timeline')
    return {name: end - begin for (_, begin), (name, end) in zip(stamps, stamps[1:])}


def tail(cpu, native, end, endpoint):
    # The WSI call returns on the app thread. A presentation or capture can
    # already have happened. Include only the part of the call before the endpoint.
    submitted = min(native['submittedNs'], end)
    return phases(cpu + [('submitAndPresentBeforeEndpoint', submitted), (endpoint, end)])


def ranked(rows, key, percentile):
    ordered = sorted(rows, key=key)
    return ordered[ceil(len(rows) * percentile / 100) - 1]


def endpoint_summary(samples, name):
    selected = [row for row in samples if name in row]
    if not selected:
        return dict(samples=0)
    p95 = ranked(selected, lambda row: row[name]['totalNs'], 95)
    times = {}
    for field in ['totalNs', *p95[name]['stagesNs']]:
        entries = [r[name]['totalNs'] if field == 'totalNs' else r[name]['stagesNs'][field] for r in selected]
        times[field] = {f'p{q}': ranked(entries, lambda n: n, q) for q in (50, 95)}
    return dict(samples=len(selected), timingsNs=times, p95Sample=p95)


def timing_range(values):
    return {f'p{q}': ranked(values, lambda n: n, q) for q in (50, 95)}


def summarize(directory, start_index=50000):
    present_only = (directory / 'input-present.json').exists()
    capture = json.loads((directory / ('input-present.json' if present_only else 'capture.json')).read_text())
    if present_only:
        require(capture['captureRequests'] == 0 and 'region' not in capture and
                capture['endpoint'] == 'virtual-key submission to application surface presentation',
                'Expected capture-free presentation recording')
    count, warmups = capture['steps'], capture['warmup_steps']
    require(count > 0 and warmups >= 0, 'Invalid probe step count')
    captures = capture['forward']['samples_us']
    require(len(captures) == count, 'Missing scored probe samples')
    origin = json.loads((directory / 'origin.json').read_text())
    require(len(origin['bootstrap']) == 1 and not origin['blockedRequests'], 'Origin audit did not pass')
    pin = origin['bootstrap'][0]['recipePin']
    native = indexed(records(directory / 'native.jsonl'), 'seq')
    report = records(directory / 'worker.jsonl')
    workers = indexed([r for r in report if r['event'] == 'scroll'], 'offset')
    probes = defaultdict(list)
    for r in records(directory / 'probe.jsonl'):
        probes[r['sample']].append(r)
    require(set(probes) == set(range(-warmups, count)), 'Missing or unexpected probe inputs')
    require(set(native) == set(range(1, count + warmups + 1)) and len(workers) == len(native),
            'Incomplete native or worker input sequence')
    feedback_path = directory / 'present.jsonl'
    feedback = records(feedback_path) if feedback_path.exists() else []
    clocks = [r for r in feedback if r['type'] == 'clock']
    require(len(clocks) <= 1, 'Multiple compositor presentation clocks in one run')
    monotonic = bool(clocks and clocks[0]['monotonic'])
    feedback = indexed([r for r in feedback if r['type'] != 'clock'], 'seq')
    require(feedback.keys() <= native.keys(), 'Presentation feedback has an unrecognized sequence')
    samples = []
    previous_ready = previous_present = 0
    for index in range(-warmups, count):
        seq = index + warmups + 1
        expected_offset = (start_index + seq * 5) * 48
        n = native[seq]
        require(n['key'] == 'PageDown' and n['offset'] == expected_offset,
                f'Unexpected native key or offset for sequence {seq}')
        w = workers[expected_offset]
        first_row = expected_offset // 48 - 2
        end_row = min(100000, expected_offset // 48 + 7)
        require((w['count'], w['first'], w['end'], w['mounted']) ==
                (100000, first_row, end_row, end_row - first_row)
                and not w['cacheHit'] and w['recipePin'] == pin and w['pageSource'] == 'local-pin'
                and w['edenPageRequests'] == 0 and w['pageFetchNs'] == 0, f'Expected a fresh local page for {seq}')
        attempts = probes[index]
        first, last = attempts[0], attempts[-1]
        start = first['inputNs']
        ready = last['presentNs'] if present_only else last['readyNs']
        require(start > previous_ready, f'Probe inputs overlap at {index}')
        previous_ready = ready
        if present_only:
            require(len(attempts) == 1 and last['key'] == 109 and last['seq'] == seq
                    and 'readyNs' not in last and 'requestNs' not in last
                    and monotonic and feedback[seq]['type'] == 'presented'
                    and feedback[seq]['presentNs'] == ready, f'Expected matching feedback at {index}')
            check_order([('input', start), ('key flush', last['inputFlushNs']), ('present', ready)], f'key {index}')
        else:
            require(last['matched'] and not any(a['matched'] for a in attempts[:-1]),
                    f'No unique first matching capture for input {index}')
            for attempt in attempts:
                require(attempt['inputNs'] == start and attempt['key'] == 109, f'Mismatched input {index}')
                check_order([('input', start), ('request', attempt['requestNs']),
                             ('copy', attempt['copyNs']), ('ready', attempt['readyNs'])], f'capture {index}')
            require(all(a['readyNs'] <= b['requestNs'] for a, b in zip(attempts, attempts[1:])),
                    f'Overlapping probe attempts at {index}')
        if index >= 0:
            require(abs(ready - start - round(captures[index] * 1000)) <= 1,
                    f'Endpoint differs from scored probe output at {index}')
        # Socket writes can return after the peer has read their bytes. Use
        # causal read/encode boundaries for the additive budget across processes.
        check_order([(field, n[field]) for field in ('dispatchNs', 'requestNs', 'sentNs', 'receivedNs',
                    'handledNs', 'waitedNs', 'acquiredNs', 'encodedNs', 'submittedNs')], f'native {index}')
        if w.get('transport') == 'in-process':
            require(w['replyBytes'] == 0, 'Unexpected renderer traffic')
            cpu = [('input', start), ('inputToDispatch', n['dispatchNs']), ('dispatchToRequest', n['requestNs']),
                   ('enterWorkspace', n['sentNs']), ('dispatchWorkspaceEvent', w['prepareStartNs']),
                   ('locatePage', w['providerStartNs']), ('prepareLocalRows', w['providerStartNs'] + w['localRecipeNs']),
                   ('projectRows', w['prepareStartNs'] + w['prepareNs']), ('finishScene', n['receivedNs'])]
        else:
            check_order([(field, w[field]) for field in ('requestReadNs', 'eventDecodedNs', 'prepareStartNs',
                        'providerStartNs', 'sceneReadyNs', 'replyEncodedNs', 'replySentNs')], f'worker {index}')
            cpu = [('input', start), ('inputToDispatch', n['dispatchNs']), ('dispatchToRequest', n['requestNs']),
                   ('requestToWorkerRead', w['requestReadNs']), ('decodeRequest', w['eventDecodedNs']),
                   ('dispatchWorkerEvent', w['prepareStartNs']), ('locatePage', w['providerStartNs']),
                   ('localPageProvider', w['providerStartNs'] + w['localRecipeNs']),
                   ('validateAndProjectRows', w['prepareStartNs'] + w['prepareNs']), ('finishScene', w['sceneReadyNs']),
                   ('encodeReply', w['replyEncodedNs']), ('replyToNativeRead', n['receivedNs'])]
        cpu += [('applyNativeScene', n['handledNs']), ('waitForFrameSlot', n['waitedNs']),
               ('acquireImageAndBeginCommands', n['acquiredNs']), ('encodeFrame', n['encodedNs'])]
        row = dict(sample=index, seq=seq, offset=expected_offset, firstRowIndex=w['first'], endRowIndex=w['end'],
                   inputNs=start, pagePreparationNs=w['prepareNs'],
                   nativeSubmitCallNs=n['submittedNs'] - n['encodedNs'], replyBytes=w['replyBytes'])
        if 'foilCalls' in w:
            row['foilCalls'] = w['foilCalls']
        if not present_only:
            capture_stages = tail(cpu, n, ready, 'submitReturnToFirstMatchingCapture')
            row.update(attempts=len(attempts), firstMatchingReadyNs=ready, observedCopyTimestampNs=last['captureNs'],
                       capture=dict(totalNs=ready-start, stagesNs=capture_stages))
        f = feedback.get(seq)
        if f is None:
            state = 'missing'
        elif f['type'] == 'discarded':
            state = 'discarded'
        else:
            require(f['type'] == 'presented', f'Unknown feedback type at {seq}: {f["type"]}')
            stamp = f['presentNs']
            state = 'presented'
            if stamp == 0:
                state = 'zeroTime'
            elif not monotonic:
                state = 'otherClock'
            elif stamp < max(n['encodedNs'], previous_present) or stamp > f['receiptNs']:
                state = 'outOfOrderTime'
            else:
                previous_present = stamp
                present_stages = tail(cpu, n, stamp, 'submitReturnToPresentation')
                row.update(presentation=dict(totalNs=stamp-start, stagesNs=present_stages), presentNs=stamp,
                           presentationMinusSubmitReturnNs=stamp-n['submittedNs'],
                           receiptMinusPresentationNs=f['receiptNs']-stamp)
                if not present_only:
                    row['captureReadyMinusPresentationNs'] = ready - stamp
        if present_only:
            require(state == 'presented', f'Invalid surface presentation for input {index}')
        row['feedback'] = state
        if index >= 0:
            samples.append(row)
    feedback_counts = dict(Counter(row['feedback'] for row in samples))
    presented = [row for row in samples if row['feedback'] == 'presented']
    fields = ['presentationMinusSubmitReturnNs', 'receiptMinusPresentationNs']
    if not present_only:
        fields.append('captureReadyMinusPresentationNs')
    linked_timings = {field: timing_range([row[field] for row in presented]) for field in fields} if presented else {}
    return dict(units='ns', clock='CLOCK_MONOTONIC', warmups=warmups, recipePin=pin,
                output=capture['output'], feedbackClock=clocks[0] if clocks else None, feedbackCounts=feedback_counts,
                capture=endpoint_summary(samples, 'capture'), presentation=endpoint_summary(samples, 'presentation'),
                correlatedFeedbackTimingsNs=linked_timings, pagePreparationNs=timing_range([r['pagePreparationNs'] for r in samples]),
                captureEndpoint=None if present_only else 'First matching headless screencopy ready callback on the probe',
                presentationEndpoint='Compositor wp_presentation timestamp for this surface submission',
                quantiles='Nearest rank, excluding warmups. Per-stage quantiles are marginal; p95Sample stages add to its endpoint.',
                samples=samples)


def pool_present_only(root):
    groups = defaultdict(list)
    setup = None
    trials = []
    for name in ('after-1', 'before-1', 'before-2', 'after-2'):
        folder = root / ('presentation-' + name)
        data = json.loads((folder / 'input-present.json').read_text())
        report = summarize(folder)
        current = dict(endpoint=data['endpoint'], output=data['output'], window=data['window'],
                       vkDriverFiles=data['vk_driver_files'], recipePin=report['recipePin'])
        require((setup is None or setup == current) and data['window']['fullscreen'] and
                data['window']['drm_devices'] and data['output'] == dict(width=640, height=760, refresh=240000),
                'Capture-free runs used different display or recipe setups')
        setup = current
        require((len(report['samples']), report['warmups']) == (64, 1), 'Different capture-free sample counts')
        trials.append(dict(run=name, captureRequests=0, bootstrapRequests=1, scrollRequests=0,
                           freshMeasuredPages=64, presentedIncludingWarmup=65,
                           timingsNs=report['presentation']['timingsNs']['totalNs']))
        for row in report['samples']:
            row['run'] = name
            groups[name.split('-')[0]].append(row)
    modes = {}
    for mode, rows in groups.items():
        modes[mode] = dict(presentation=endpoint_summary(rows, 'presentation'),
                           pagePreparationNs=timing_range([r['pagePreparationNs'] for r in rows]))
    return dict(units='ns', setup=setup, trials=trials, modes=modes,
                quantiles='Nearest rank over raw keys after warmup. Per-stage quantiles are marginal. '
                          'The stages of each real p95-ranked key sum to its presentation latency.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--start-index', type=int, default=50000, help='initial first visible row (zero-based)')
    parser.add_argument('--pool-present-only', action='store_true',
                        help='join both before and after capture-free trial pairs within this directory')
    args = parser.parse_args()
    if args.pool_present_only:
        report = pool_present_only(args.directory)
        target = args.directory / 'presentation-only-summary.json'
    else:
        report = summarize(args.directory, args.start_index)
        target = args.directory / 'summary.json'
    target.write_text(json.dumps(report, indent=2) + '\n')
    print(target)

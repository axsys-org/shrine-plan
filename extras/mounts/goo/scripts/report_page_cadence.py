"""Report input deadlines, unique surface presentations and Sway phases for fresh Page Downs."""
import argparse
from bisect import bisect_right
from collections import Counter
import json
from math import ceil
from pathlib import Path

from summarize_virtual_page_trace import indexed, records, require


PHASES = [('toSurfaceCommit', 'commit'), ('toStateApplied', 'applied'), ('toOutputFrame', 'outputFrame'),
          ('toBuild', 'buildBegin'), ('buildToOutputCommit', 'outputCommit')]


def stats(values):
    ordered = sorted(values)
    return {f'p{p}': ordered[ceil(len(ordered) * p / 100) - 1] for p in (50, 95, 99, 100)}


def compositor_trace(path):
    # Each feedback request in the closed-loop diagnostic has its own
    # attached buffer, following commit, and presented event on one surface.
    frames = {}
    events = {}
    for line in path.read_text().splitlines():
        raw, event, obj, arg = line.split()
        stamp = int(raw)
        if event == 'request':
            events = {}
            surface, feedback_id = obj, arg
        if not events and event != 'request':
            continue
        if event in ('attach', 'commit', 'applied') and obj != surface:
            continue
        if event == 'presented':
            require(obj == feedback_id, 'Unexpected surface feedback object')
            end = stamp - (stamp - int(arg)) % 10**9
            require(end not in frames and events['request'] <= events['attach'] <= events['commit'] <= end,
                    'Feedback did not cover a fresh surface commit')
            frames[end] = events
            events = {}
        else:
            events[event] = stamp
    return frames


def paced_output_trace(path, feedback):
    """Join the probe's ordered requests to actual surface commits and output timestamps."""
    frames, commits = [], []
    outstanding = {}
    pending = None
    count = verified = 0
    verify_fifo = all(f['type'] == 'presented' for f in feedback.values())
    for line in path.read_text().splitlines():
        raw, event, obj, arg = line.split()
        stamp = int(raw)
        if event == 'outputFrame':
            frames.append(stamp)
        elif event == 'outputCommit':
            commits.append(stamp)
        elif not verify_fifo:
            continue
        elif event == 'request':
            require(pending is None and arg not in outstanding, 'Overlapping uncommitted page feedback')
            count += 1
            pending = dict(surface=obj, feedback=arg, attached=False)
        elif pending and pending['surface'] == obj:
            if event == 'attach':
                pending['attached'] = True
            elif event == 'commit':
                require(pending['attached'], 'Page feedback on a commit without an attached buffer')
                outstanding[pending['feedback']] = count
                pending = None
        if event == 'presented':
            seq = outstanding.pop(obj)
            require(feedback[seq]['presentNs'] % 10**9 == int(arg) and
                    0 <= stamp - feedback[seq]['presentNs'] < 10**9, 'Different surface presentation')
            verified += 1
    if verify_fifo:
        require(not outstanding and pending is None and count == verified == len(feedback), 'Incomplete FIFO trace')
    return frames, commits, verified if verify_fifo else None


def report(folder, start):
    paced = (folder / 'paced.json').exists()
    probe = json.loads((folder / ('paced.json' if paced else 'input-present.json')).read_text())
    require(probe['captureRequests'] == 0 and not probe['screencopyBound'] and probe['warmup_steps'] == 1
            and probe['output']['refresh'] == 240000, 'Expected screencopy-free 240 Hz probe')
    inputs = indexed(records(folder / 'probe.jsonl'), 'seq')
    native = indexed(records(folder / 'native.jsonl'), 'seq')
    clock, *feedback = records(folder / 'present.jsonl')
    require(clock['clockId'] == 1 and clock['monotonic'], 'Incompatible clocks')
    feedback = indexed(feedback, 'seq')
    require(inputs.keys() == native.keys() == feedback.keys() == set(range(1, probe['steps'] + 2)), 'Missing keys')
    worker = indexed([r for r in records(folder / 'worker.jsonl') if r['event'] == 'scroll'], 'offset')
    origin = json.loads((folder / 'origin.json').read_text())
    require(len(origin['bootstrap']) == 1 and not origin['blockedRequests'], 'Unexpected origin request')
    phase_path = folder / 'compositor-phases.txt'
    phases = compositor_trace(phase_path) if phase_path.exists() and not paced else {}
    rows = []
    discarded = 0
    for seq in sorted(inputs):
        i, n, f = inputs[seq], native[seq], feedback[seq]
        offset = (start + seq * 5) * 48
        w = worker[offset]
        require(n['offset'] == offset and w['mounted'] == 9 and w['count'] == 100000 and not w['cacheHit']
                and w['pageSource'] == 'local-pin' and w['recipePin'] == origin['bootstrap'][0]['recipePin']
                and w['edenPageRequests'] == 0 and w['foilCalls'] == 0, 'Expected a fresh indexed page')
        if seq == 1:
            continue
        if f['type'] == 'discarded':
            discarded += 1
            continue
        end, begin, submit = f['presentNs'], i['inputNs'], n['submittedNs']
        require(f['type'] == 'presented' and n['encodedNs'] <= end <= f['receiptNs'], 'Invalid feedback')
        row = dict(seq=seq, inputNs=begin, presentNs=end, latency=end-begin, beforeDispatch=n['dispatchNs']-begin,
                   afterSubmit=end-submit, submitCall=submit-n['encodedNs'])
        if phases:
            p = phases[end]
            # Clip an overlapping call to the post-submit interval. The server
            # can receive a commit before the client returns from present.
            cursor = min(submit, end)
            for label, event in PHASES:
                boundary = min(end, max(cursor, p[event]))
                row[label] = boundary - cursor
                cursor = boundary
            row['outputCommitToPresent'] = end - cursor
        rows.append(row)
    unique = sorted({r['presentNs'] for r in rows})
    intervals = [b-a for a, b in zip(unique, unique[1:])]
    misses = [r for r in rows if r['latency'] * 240 >= 10**9]
    data = dict(units='ns', offered=probe['steps'], discarded=discarded, uniquePresentations=len(unique),
                underBudget=len(rows)-len(misses), latency=stats([r['latency'] for r in rows]),
                maxLatencyKey=max(rows, key=lambda r:r['latency']), window=probe['window'], output=probe['output'],
                workload='paced-240' if paced else 'jitter', recipePin=origin['bootstrap'][0]['recipePin'])
    if phases:
        data['key61'] = next((r for r in rows if r['seq'] == 61), None)
        stage_names = [label for label, _ in PHASES] + ['outputCommitToPresent']
        data['missDominantPostSubmitStage'] = dict(Counter(
            max(stage_names, key=r.get) for r in misses if r['afterSubmit'] > r['latency']/2))
    if paced:
        first, last = inputs[2], inputs[probe['steps']+1]
        data.update(inputHz=(len(inputs)-2)*1e9/(last['inputNs']-first['inputNs']),
                    presentedHz=len(intervals)*1e9/(unique[-1]-unique[0]),
                    interval=stats(intervals), gapsOverTwoRefreshes=sum(d*240 > 2*10**9 for d in intervals),
                    lastKey=rows[-1], beforeDispatch=stats([r['beforeDispatch'] for r in rows]),
                    submitCall=stats([r['submitCall'] for r in rows]))
        for name, start_stamp, end_stamp in (
                ('preparePage', 'dispatchNs', 'handledNs'),
                ('waitForFrameSlot', 'handledNs', 'waitedNs'),
                ('resetAndAcquire', 'waitedNs', 'acquiredNs'),
                ('encodeAndRegisterFeedback', 'acquiredNs', 'encodedNs')):
            data[name] = stats([native[s][end_stamp] - native[s][start_stamp] for s in inputs if s != 1])
        if not discarded and len(unique) == len(rows):
            require([r['presentNs'] for r in rows] == unique, 'Presentations reordered')
            dispatches = [native[r['seq']]['dispatchNs'] for r in rows]
            require(dispatches == sorted(dispatches), 'Dispatches reordered')
            waiting = [idx - bisect_right(dispatches, r['inputNs']) for idx, r in enumerate(rows)]
            outstanding = [idx - bisect_right(unique, r['inputNs']) for idx, r in enumerate(rows)]
            data['queueBeforeEachInput'] = dict(maxUndispatched=max(waiting), finalUndispatched=waiting[-1],
                maxUnpresented=max(outstanding), finalUnpresented=outstanding[-1],
                blocks=[dict(firstSeq=rows[i]['seq'], inputs=len(rows[i:i+1024]),
                             medianUndispatched=stats(waiting[i:i+1024])['p50'],
                             medianUnpresented=stats(outstanding[i:i+1024])['p50'])
                        for i in range(0, len(rows), 1024)])
        if phase_path.exists():
            frames, commits, verified = paced_output_trace(phase_path, feedback)
            if verified is not None:
                data['verifiedBufferCommitsIncludingWarmup'] = verified
            frames = [t for t in frames if unique[0] <= t <= unique[-1]]
            commits = [t for t in commits if unique[0] <= t <= unique[-1]]
            data['outputFrameHz'] = (len(frames)-1)*1e9/(frames[-1]-frames[0])
            data['outputFrameIntervals'] = stats([b-a for a,b in zip(frames, frames[1:])])
            # Only count intervals containing a single actual output commit.
            build, wait = [], []
            for a, b in zip(frames, frames[1:]):
                idx = bisect_right(commits, a)
                if bisect_right(commits, b) == idx + 1:
                    build.append(commits[idx] - a)
                    wait.append(b - commits[idx])
            if build:
                data['frameClock'] = dict(intervals=len(build), meanFrameToCommit=sum(build)/len(build),
                                          meanCommitToNextFrame=sum(wait)/len(wait))
    return data


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--start-index', type=int, default=50000)
    args = parser.parse_args()
    output = report(args.folder, args.start_index)
    (args.folder / 'cadence-summary.json').write_text(json.dumps(output, indent=2) + '\n')
    print(json.dumps(output, indent=2))

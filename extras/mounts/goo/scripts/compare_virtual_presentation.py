"""Compare fresh Petafab and GPUI Kit pages at the Wayland surface presentation endpoint."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

from check_virtual_pane import PACKAGE, TITLE, Seat, crop, open_pane, write_json
from headless_wayland import private_seat
from summarize_virtual_page_trace import check_order, indexed, ranked, records, require, summarize
from trace_virtual_page import trace_page


HOSTS = ('petafab', 'gpui-kit')
START = {'front': 0, 'middle': 50000}
ENDPOINT = 'virtual-key submission to application surface presentation'
OUTPUT = dict(width=640, height=760, refresh=240000)


def read(path):
    return json.loads(path.read_text())


def sha(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def trial_order(trial):
    depths = list(START) if trial % 2 else list(reversed(START))
    for depth in depths:
        hosts = HOSTS if (trial + (depth == 'middle')) % 2 else reversed(HOSTS)
        for host in hosts:
            yield depth, host


def join(folder, host, start, steps):
    probe = read(folder / 'input-present.json')
    require(probe['endpoint'] == ENDPOINT and not probe['screencopyBound'] and probe['captureRequests'] == 0
            and 'region' not in probe,
            'Expected surface feedback with no readback during input')
    require((probe['steps'], probe['warmup_steps']) == (steps, 1), 'Different number of fresh inputs')
    window = probe['window']
    require(probe['output'] == OUTPUT and window['title'] == TITLE[host] and window['fullscreen']
            and window['rect'] == dict(x=0, y=0, width=640, height=760)
            and window['drm_devices'] and probe['vk_driver_files'], 'Unmatched window, GPU or output mode')
    inputs = indexed(records(folder / 'probe.jsonl'), 'seq')
    native = indexed(records(folder / 'native.jsonl'), 'seq')
    feedback = records(folder / 'present.jsonl')
    require(feedback[0]['type'] == 'clock' and feedback[0]['monotonic'] and feedback[0]['clockId'] == 1,
            'Compositor timestamps must use Linux CLOCK_MONOTONIC')
    frames = indexed(feedback[1:], 'seq')
    sequence = set(range(1, steps + 2))
    raw_us = probe['forward']['samples_us']
    require(inputs.keys() == native.keys() == frames.keys() == sequence and len(raw_us) == steps,
            'Input, page and surface commit must join one to one, including warmup')
    pin = None
    if host == 'petafab':
        audit = read(folder / 'origin.json')
        require(len(audit['bootstrap']) == 1 and not audit['blockedRequests'], 'Unexpected Eden request')
        pin = audit['bootstrap'][0]['recipePin']
        require(pin, 'Missing published recipe')
        worker = indexed([r for r in records(folder / 'worker.jsonl') if r['event'] == 'scroll'], 'offset')
        require(len(worker) == len(sequence), 'Missing or extra worker pages')

    rows = []
    previous_receipt = 0
    for seq in sorted(sequence):
        sample = seq - 2  # One warmup
        event, page, frame = inputs[seq], native[seq], frames[seq]
        first_visible = start + 5 * seq
        offset = first_visible * 48
        require(event['sample'] == sample and event['key'] == 109 and
                not ({'requestNs', 'copyNs', 'readyNs'} & event.keys()), f'Unexpected probe sample {sample}')
        require(page['key'] == 'PageDown' and page['offset'] == offset, f'Incorrect page target {seq}')
        require(frame['type'] == 'presented' and event['presentNs'] == frame['presentNs'],
                f'Surface feedback missing, discarded or mismatched at {seq}')
        if host == 'petafab':
            w = worker[offset]
            require((w['count'], w['first'], w['end'], w['mounted']) ==
                    (100000, first_visible - 2, first_visible + 7, 9) and
                    not w['cacheHit'] and w['recipePin'] == pin and w['pageSource'] == 'local-pin'
                    and w['edenPageRequests'] == 0 and w['pageFetchNs'] == 0, f'Expected a fresh local page {seq}')
            if sample >= 0:
                require(w['foilCalls'] == 0, f'Indexed page {seq} called the Foil evaluator')
            prepared = page['encodedNs']
        else:
            require(page['firstVisibleIndex'] == first_visible, f'Kit painted the wrong row on page {seq}')
            prepared = page['paintNs']
        start_ns, present = event['inputNs'], frame['presentNs']
        require(start_ns > previous_receipt, f'Outstanding surface feedback at input {sample}')
        check_order([('input', start_ns), ('flush', event['inputFlushNs']), ('presentation', present)],
                    f'probe {sample}')
        check_order([('input', start_ns), ('dispatch', page['dispatchNs']), ('page', prepared),
                     ('presentation', present), ('feedback receipt', frame['receiptNs'])], f'page {seq}')
        previous_receipt = frame['receiptNs']
        if sample >= 0:
            elapsed = present - start_ns
            require(abs(elapsed - round(raw_us[sample] * 1000)) <= 1, 'Probe and surface interval differ')
            row = dict(seq=seq, firstVisibleIndex=first_visible, inputNs=start_ns, dispatchNs=page['dispatchNs'],
                       presentNs=present, latencyNs=elapsed)
            if host == 'petafab':
                row.update(pageSource=w['pageSource'], cacheHit=w['cacheHit'], foilCalls=w['foilCalls'],
                           encodedNs=prepared, pagePreparationNs=w['prepareNs'])
            else:
                row['paintNs'] = prepared
            rows.append(row)
    return rows, dict(gpu=window['drm_devices'], vkDriverFiles=probe['vk_driver_files'], output=OUTPUT), pin


def stats(values):
    under = sum(v * 240 < 10**9 for v in values)
    return dict(samples=len(values), **{f'p{p}Ns': ranked(values, lambda n: n, p) for p in (50, 95, 99)},
                underOneRefresh=under, underOneRefreshFraction=under / len(values))


def analyze(root):
    setup = read(root / 'setup.json')
    keys = {host: [] for host in HOSTS}
    depths = {d: {host: [] for host in HOSTS} for d in START}
    trial_summaries = []
    display = pin = None
    petafab_pages = []
    for trial in range(1, setup['trials'] + 1):
        per_trial = {host: [] for host in HOSTS}
        for d, host in trial_order(trial):
            folder = root / f'trial-{trial}' / d / host
            rows, actual_display, recipe = join(folder, host, START[d], setup['steps'])
            require(display is None or actual_display == display, 'Hosts ran on different graphics devices or outputs')
            display = actual_display
            if recipe:
                require(pin is None or pin == recipe, 'The published recipe changed')
                pin = recipe
                petafab_pages.extend(rows)
            for row in rows:
                row.update(trial=trial, depth=d)
            keys[host].extend(rows)
            latencies = [r['latencyNs'] for r in rows]
            per_trial[host].extend(latencies)
            depths[d][host].extend(latencies)
            write_json(folder / 'joined.json', rows)
        trial_summaries.append(dict(trial=trial, order=list(trial_order(trial)),
                                    hosts={h: stats(per_trial[h]) for h in HOSTS}))
    pooled = {}
    for h, rows in keys.items():
        result = stats([r['latencyNs'] for r in rows])
        key = ranked(rows, lambda r: r['latencyNs'], 95)
        trial_p95s = [t['hosts'][h]['p95Ns'] for t in trial_summaries]
        result.update(p95Key=key, trialP95RangeNs=[min(trial_p95s), max(trial_p95s)])
        if h == 'gpui-kit':
            result['p95KeyStagesNs'] = dict(inputToDispatch=key['dispatchNs'] - key['inputNs'],
                                            dispatchToTargetRowPaint=key['paintNs'] - key['dispatchNs'],
                                            targetRowPaintToPresentation=key['presentNs'] - key['paintNs'])
        else:
            folder = root / f'trial-{key["trial"]}' / key['depth'] / h
            trace = summarize(folder, start_index=START[key['depth']])
            stages = next(row for row in trace['samples'] if row['seq'] == key['seq'])
            require(stages['presentation']['totalNs'] == key['latencyNs'], 'Petafab p95 trace endpoint differs')
            result['p95KeyStagesNs'] = stages['presentation']['stagesNs']
            key.update(replyBytes=stages['replyBytes'], pagePreparationNs=stages['pagePreparationNs'],
                       foilCalls=stages['foilCalls'])
        pooled[h] = result
    report = dict(endpoint=ENDPOINT, setup=setup, display=display, recipePin=pin, trials=trial_summaries, pooled=pooled,
                  byDepth={d: {h: stats(depths[d][h]) for h in HOSTS} for d in START},
                  audit=dict(captureRequestsDuringInput=0, petafabBootstrapRequests=2 * setup['trials'],
                             petafabScrollRequests=0, petafabPageSources=sorted({r['pageSource'] for r in petafab_pages}),
                             petafabScoredCacheMisses=sum(not r['cacheHit'] for r in petafab_pages),
                             petafabScoredFoilCalls=sum(r['foilCalls'] for r in petafab_pages)),
                  quantile='Nearest rank over every measured key. One warmup excluded per window.')
    write_json(root / 'comparison.json', report)
    print(json.dumps(report['pooled'], indent=2), flush=True)


def kit_smoke(args, env):
    trace_page(args, env, args.out, 'gpui-kit', 50000)
    keys = args.steps + 1
    join(args.out, 'gpui-kit', 50000, args.steps)
    verifier = PACKAGE / 'scripts/bench-gpui-input/check-present-commits.py'
    commits = json.loads(subprocess.check_output(
        [sys.executable, verifier, args.out / 'gpui-kit.log', args.out / 'native.jsonl', str(keys)]))
    reference = args.out / 'stock'
    reference.mkdir()
    stock = argparse.Namespace(**vars(args))
    stock.reference, stock.kit_smoke = args.stock_reference, False
    with open_pane(stock, Seat(env, args.probe), reference, 'gpui-kit', 100000, 50000 + 5 * keys):
        band = (18, 65, 122, 135)
        final = crop(args.out / 'final.png', band)
        require(final != crop(args.out / 'gpui-kit-initial.png', band), 'Kit labels stayed on the first page')
        require(final == crop(reference / 'gpui-kit-initial.png', band), 'Kit labels differ from the stock target page')
    write_json(args.out / 'verified.json', dict(committedBuffers=keys, commits=commits, lastFirstVisibleIndex=50000 + 5*keys,
                                                pixelRegion=band, matchedStock=True))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('url', help='Published virtual-ledger URL, or "analyze" for an existing sweep')
    p.add_argument('out', type=Path)
    p.add_argument('--renderer', type=Path)
    p.add_argument('--reference', type=Path, help='presentation-instrumented GPUI Kit fixture')
    p.add_argument('--probe', type=Path)
    p.add_argument('--presentation-library', type=Path)
    p.add_argument('--kit-smoke', action='store_true', help='check Kit surface commits and final pixels before scoring')
    p.add_argument('--stock-reference', type=Path, help='unmodified Kit fixture for the smoke replay')
    p.add_argument('--kit-proof', type=Path, help='verify scoring uses the binaries from a successful Kit smoke run')
    p.add_argument('--steps', type=int, default=64, help='fresh scored Page Downs per window')
    p.add_argument('--trials', type=int, default=4)
    args = p.parse_args()
    if args.url == 'analyze':
        analyze(args.out)
        return
    if not all((args.probe, args.presentation_library, args.reference)) or (args.kit_smoke and not args.stock_reference):
        p.error('supply the probe, presentation library and GPUI reference; a smoke run also needs the stock reference')
    if not 1 <= args.steps <= 9998 or args.trials < 2 or args.trials % 2:
        p.error('use 1–9998 steps and an even number of counterbalanced trials')
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=False)
    args.local_pin = args.present_only = True
    if args.kit_smoke:
        args.steps = 3
    setup = dict(trials=args.trials, steps=args.steps, warmups=1, startIndices=START, count=100000,
                 fonts={f.name: sha(f) for f in sorted((PACKAGE.parent / 'explorer').glob('goo-Sans*.ttf'))},
                 binaries={name: dict(path=str(path.resolve(strict=True)), sha256=sha(path))
                           for name, path in vars(args).items() if
                           name in ('renderer', 'reference', 'probe', 'presentation_library', 'stock_reference') and path})
    if args.kit_proof:
        smoke = read(args.kit_proof / 'verified.json')
        built = read(args.kit_proof / 'setup.json')['binaries']
        require(smoke['matchedStock'] and smoke['committedBuffers'] == 4, 'Incomplete smoke run')
        require(all(setup['binaries'][k]['sha256'] == built[k]['sha256']
                    for k in ('reference', 'probe', 'presentation_library')), 'Changed binaries after Kit validation')
        setup['kitProof'] = dict(path=str(args.kit_proof.resolve()), **smoke)
    write_json(args.out / 'setup.json', setup)
    with private_seat('sway', 'swaymsg', 240, args.out / 'compositor.log') as env:
        if args.kit_smoke:
            kit_smoke(args, env)
            return
        for trial in range(1, args.trials + 1):
            for depth, host in trial_order(trial):
                folder = args.out / f'trial-{trial}' / depth / host
                folder.mkdir(parents=True)
                trace_page(args, env, folder, host, START[depth])
                join(folder, host, START[depth], args.steps)
                print(f'Validated {host}, {depth}, trial {trial}', flush=True)
    analyze(args.out)


if __name__ == '__main__':
    main()

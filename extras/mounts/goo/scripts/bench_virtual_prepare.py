"""Profile the first viewport, new pages and revisits in a real Petafab workspace."""
import argparse
import json
import math
from pathlib import Path
import random
from time import perf_counter_ns
from urllib.parse import parse_qsl, urlencode, urlsplit
from urllib.request import Request, urlopen

from native_workspace import window, workload as foil_workload


def entry(url, count):
    parts = urlsplit(url)
    query = dict(parse_qsl(parts.query), rows=count, start=0)
    return parts._replace(query=urlencode(query)).geturl()


def exercise(url, count, width, plan, local_pin):
    with window(entry(url, count)) as send:
        return measure_windows(send, count, width, plan, local_pin)


def measure_windows(send, count, width, plan, local_pin):
    first = send('viewport', width=width + 24, height=760)
    first_view = first['windowNs']
    pane, = first['panes']
    initial, = first['metrics']
    if (initial['count'], pane['h'], pane['w']) != (count, 240, width):
        raise ValueError('Expected the published ledger with a five-row viewport')
    if local_pin and initial['pageSource'] != 'local-pin':
        raise ValueError('First viewport did not use the published local Foil pin')
    rows = []

    for kind, index, expected in plan:
        frame = send('scroll', id=pane['id'], offset=expected['offset'])
        metrics, = frame['metrics']
        hit = expected['cacheHit']
        local = metrics['pageSource'] == 'local-pin'
        if (not expected.items() <= metrics.items()
                or (local_pin and not local)
                or bool(metrics['pageFetchNs']) != (not hit and not local)
                or (local and (bool(metrics['localRecipeNs']) == hit or not metrics['recipePin']))
                or frame['panes'] != [dict(pane, offset=expected['offset'])]):
            raise ValueError(f'Unexpected preparation at {count}/{width}/{kind}/{index}: {metrics}')
        rows.append(dict(workload=kind, firstVisible=index, width=width, windowNs=frame['windowNs'], **metrics))
    return rows, first_view


def quantiles_ns(values):
    ordered = sorted(values)
    return {f'p{q}': ordered[math.ceil(len(values) * q / 100) - 1] for q in (50, 95, 99)}


def profile_endpoint(url, count, width, offsets):
    parts = urlsplit(url)
    with urlopen(Request(entry(url, count), headers={'Accept': 'application/json'}), timeout=90) as response:
        pane = json.load(response)
    observations = []
    for offset in offsets:
        query = urlencode(dict(pane["params"], width=width, height=pane["height"], offset=offset))
        target = parts._replace(path=pane["page"], query=query, fragment='').geturl()
        request = Request(target, headers={'Accept': 'application/json'})
        start = perf_counter_ns()
        with urlopen(request, timeout=90) as response:
            headers = perf_counter_ns()
            body = response.read()
            received = perf_counter_ns()
        data = json.loads(body)
        decoded = perf_counter_ns()
        if data['revision'] != pane["revision"] or data['offset'] != offset or len(data['rows']) != 9:
            raise ValueError('HTTP timing did not retrieve the requested nine-row page')
        observations.append(dict(offset=offset, bytes=len(body), headersNs=headers-start,
                                 bodyNs=received-headers, jsonNs=decoded-received, totalNs=decoded-start))
    return dict(count=count, width=width, observations=observations,
                timings={key: quantiles_ns([row[key] for row in observations])
                         for key in ('headersNs', 'bodyNs', 'jsonNs', 'totalNs')})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('url', help='published /virtual-ledger URL')
    parser.add_argument('output', type=Path, help='directory to receive summary.json and windows.jsonl')
    parser.add_argument('--sizes', type=int, nargs='+', default=[100, 1000, 10000, 100000])
    parser.add_argument('--widths', type=int, nargs='+', default=[616, 366], help='content widths in CSS pixels')
    parser.add_argument('--http-detail', action='store_true',
                        help='also time response headers, body and decoding at the largest size')
    parser.add_argument('--local-pin', action='store_true', help='require the local Foil pin in every viewport')
    parser.add_argument('--fresh', type=int, default=48, help='distinct first-visit windows per size and width')
    parser.add_argument('--warm', type=int, default=96, help='revisits per size and width')
    parser.add_argument('--seed', type=int, default=11643)
    args = parser.parse_args()
    if (min(args.sizes) < 40 or max(args.sizes) > 100000 or min(args.widths) < 1 or max(args.widths) > 99976
            or min(args.warm, args.fresh) < 1 or min(args.sizes) - 15 < args.fresh):
        parser.error('invalid sample count for the requested row counts and widths')
    args.output.mkdir(parents=True, exist_ok=True)
    fixture = args.output / 'workloads.json'
    params = [args.seed, args.fresh, args.warm, *args.sizes]
    if args.seed < 0:
        parser.error('seed must be nonnegative')
    plans = foil_workload('samples', params, fixture)
    rng = random.Random(args.seed)
    cases = [(size, width) for width in args.widths for size in args.sizes]
    rng.shuffle(cases)
    result = {}
    with (args.output / 'windows.jsonl').open('w') as report:
        for count, width in cases:
            values, first_view = exercise(args.url, count, width, plans[str(count)], args.local_pin)
            for value in values:
                report.write(json.dumps(value, separators=(',', ':')) + '\n')
            report.flush()
            group = result.setdefault(count, {})[width] = dict(openThroughFirstSceneNs=first_view)
            for workload in ('first-visit', 'revisited'):
                samples = [v for v in values if v['workload'] == workload]
                group[workload] = dict(samples=len(samples), mounted=9,
                    windowNs=quantiles_ns([v['windowNs'] for v in samples]),
                    prepareNs=quantiles_ns([v['prepareNs'] for v in samples]),
                    pageFetchNs=quantiles_ns([v['pageFetchNs'] for v in samples]))
                if samples[0].get('pageSource') == 'local-pin':
                    pins = {v['recipePin'] for v in samples}
                    if len(pins) != 1:
                        raise ValueError('Recipe changed within a measured case')
                    group[workload].update(recipePin=pins.pop(),
                        localRecipeNs=quantiles_ns([v['localRecipeNs'] for v in samples]))
            print(count, width, group, flush=True)
    summary = dict(units='ns', seed=args.seed, widths=args.widths, sizes=args.sizes,
                   fresh=args.fresh, warm=args.warm, caseOrder=cases, results=result)
    (args.output / 'summary.json').write_text(json.dumps(summary, indent=2) + '\n')
    if args.http_detail:
        count, width = max(args.sizes), max(args.widths)
        offsets = [v['offset'] for kind, _, v in plans[str(count)] if kind == 'first-visit']
        profile = profile_endpoint(args.url, count, width, offsets)
        (args.output / 'http.json').write_text(json.dumps(profile, indent=2) + '\n')


if __name__ == '__main__':
    main()

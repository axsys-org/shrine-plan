"""Profile the first viewport, new pages and revisits in a real Petafab workspace."""
import argparse
from contextlib import closing
import json
import math
from pathlib import Path
import random
import sys
from time import perf_counter_ns
from urllib.parse import parse_qsl, urlencode, urlsplit
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from prepared_workspace import Workspace
from scene_worker import SceneSession


def exercise(url, count, width, fresh, warm, rng, local_pin):
    parts = urlsplit(url)
    query = dict(parse_qsl(parts.query), rows=count, start=0)
    start = perf_counter_ns()
    with closing(Workspace(parts._replace(query=urlencode(query)).geturl())) as workspace:
        return measure_windows(workspace, count, width, fresh, warm, rng, local_pin, start)


def measure_windows(workspace, count, width, fresh, warm, rng, local_pin, start):
    pane = workspace.virtual
    if not pane or (pane.count, pane.pitch, pane.height, pane.overscan) != (count, 48, 240, 2):
        raise ValueError('Expected the published 48 px virtual ledger with a five-row viewport')
    workspace.measure_pages = True
    session = SceneSession(workspace)
    session.event(dict(type='viewport', width=width + 24, height=760))
    first_view = perf_counter_ns() - start
    if local_pin and pane.last_metrics.get('pageSource') != 'local-pin':
        raise ValueError('First viewport did not use the published local Foil pin')
    rows = []

    def page(kind, index, hit):
        session.event(dict(type='scroll', id=pane.id, offset=index * 48))
        metrics = pane.last_metrics.copy()
        mounted = session.frame.virtual_rows
        expected = range(index - 2, index + 7)
        local = metrics.get('pageSource') == 'local-pin'
        if ((metrics['first'], metrics['end'], metrics['mounted']) != (expected.start, expected.stop, 9)
                or (local_pin and not local) or metrics['cacheHit'] != hit
                or bool(metrics['pageFetchNs']) != (not hit and not local)
                or (local and (bool(metrics['localRecipeNs']) == hit or not metrics['recipePin']))
                or [r['index'] for r in mounted] != list(expected)
                or [r['top'] for r in mounted] != [i * 48 for i in expected]
                or len(session.frame.scroll_panes) != 1 or session.frame.scroll_panes[0]['w'] != width):
            raise ValueError(f'Unexpected preparation at {count}/{width}/{kind}/{index}: {metrics}')
        rows.append(dict(workload=kind, firstVisible=index, width=width, **metrics))

    # At A B C D A E the second visit to A refreshes its recency. Admitting E
    # evicts B. The subsequent fetch of B leaves A warm.
    a, b, c, d, e = (2, 7, 12, 17, 22)
    history = ((a, False), (b, False), (c, False), (d, False),
               (a, True), (e, False), (b, False), (a, True))
    for index, hit in history:
        page('eviction', index, hit)

    # Sample uniformly from the interior and exclude all earlier visits. A
    # page can overlap its neighbor's rows but each cache key is new.
    used = {a, b, c, d, e}
    center = count // 2
    while center in used or center + 5 in used:
        center += 1
    pair = (center, center + 5)
    used.update(pair)
    for _ in range(fresh):
        index = rng.randrange(2, count - 6)
        while index in used:
            index = rng.randrange(2, count - 6)
        used.add(index)
        page('first-visit', index, False)
    for index in pair:
        page('warmup', index, False)
    for i in range(warm):
        page('revisited', pair[i % 2], True)
    return rows, first_view


def quantiles_ns(values):
    ordered = sorted(values)
    return {f'p{q}': ordered[math.ceil(len(values) * q / 100) - 1] for q in (50, 95, 99)}


def profile_endpoint(url, count, width, offsets):
    parts = urlsplit(url)
    entry_query = dict(parse_qsl(parts.query), rows=count, start=0)
    with closing(Workspace(parts._replace(query=urlencode(entry_query)).geturl())) as workspace:
        pane = workspace.virtual
    observations = []
    for offset in offsets:
        query = urlencode(dict(pane.params, width=width, height=pane.height, offset=offset))
        target = parts._replace(path=pane.path, query=query, fragment='').geturl()
        request = Request(target, headers={'Accept': 'application/json'})
        start = perf_counter_ns()
        with urlopen(request, timeout=90) as response:
            headers = perf_counter_ns()
            body = response.read()
            received = perf_counter_ns()
        data = json.loads(body)
        decoded = perf_counter_ns()
        if data['revision'] != pane.revision or data['offset'] != offset or len(data['rows']) != 9:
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
    rng = random.Random(args.seed)
    cases = [(size, width) for width in args.widths for size in args.sizes]
    rng.shuffle(cases)
    result = {}
    with (args.output / 'windows.jsonl').open('w') as report:
        for count, width in cases:
            values, first_view = exercise(args.url, count, width, args.fresh, args.warm, rng, args.local_pin)
            for value in values:
                report.write(json.dumps(value, separators=(',', ':')) + '\n')
            report.flush()
            group = result.setdefault(count, {})[width] = dict(openThroughFirstSceneNs=first_view)
            for workload in ('first-visit', 'revisited'):
                samples = [v for v in values if v['workload'] == workload]
                group[workload] = dict(samples=len(samples), mounted=9,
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
        indices = rng.sample(range(2, count - 6), args.fresh)
        profile = profile_endpoint(args.url, count, width, [i * 48 for i in indices])
        (args.output / 'http.json').write_text(json.dumps(profile, indent=2) + '\n')


if __name__ == '__main__':
    main()

"""Replay an editable published Foil list and compare real Wayland page flips against GPUI Kit."""
import argparse
from contextlib import contextmanager, nullcontext
import json
import math
from pathlib import Path
import subprocess
import time
from urllib.parse import urlencode

from compare_input_trials import compare
from headless_wayland import measure_capture, private_seat, running, wait_for

PACKAGE = Path(__file__).resolve().parents[1]
CROP = (20, 19, 52, 23)
TITLE = {'petafab': 'Petafab | Goo workspace', 'gpui-kit': 'Kit input benchmark'}


def write_json(path, data):
    path.write_text(json.dumps(data, indent=2) + '\n')


class Seat:
    def __init__(self, env, probe):
        self.env, self.probe = env, probe

    def command(self, *args):
        return subprocess.check_output(args, env=self.env)

    def sway(self, instruction):
        response = json.loads(self.command('swaymsg', '-r', instruction))
        if not all(part['success'] for part in response):
            raise ValueError(response)

    def click(self, x, y):
        self.command(self.probe, '--click', str(x), str(y))

    def wheel(self, direction, x, y):
        self.command(self.probe, '--wheel-' + direction, str(x), str(y))

    def key(self, *args):
        self.command('wtype', '-s', '250', *args, '-s', '150')

    def shot(self, path):
        self.command('grim', '-o', 'HEADLESS-1', path)


def crop(path, box):
    x, y, w, h = box
    return subprocess.check_output(['magick', path, '-crop', f'{w}x{h}+{x}+{y}', '-depth', '8', 'rgb:-'])


def stable_change(first, second):
    return sum(abs(a-b) > 45 for a, b in zip(first, second)) > 25


@contextmanager
def open_pane(args, seat, out, host, count, start, trace=None):
    if host == 'petafab' and args.local_pin:
        from check_virtual_pin import audited_origin
        origin = audited_origin(args.url)
    else:
        origin = nullcontext((args.url, None))
    with origin as (url, audit), mapped_pane(args, seat, out, host, count, start, url, trace) as process:
        if audit:
            audit.offline = True
        try:
            yield process
        finally:
            if audit:
                write_json(out / 'origin.json', audit.result())
        if audit and audit.result()['blockedRequests']:
            raise ValueError(f'Local pane attempted a remote request: {audit.result()}')


@contextmanager
def mapped_pane(args, seat, out, host, count, start, url, trace):
    title = TITLE[host]
    env = dict(seat.env, PETAFAB_FONT_DIR=str(PACKAGE.parent / 'explorer'))
    env.pop('PETAFAB_PERF_REPORT', None)
    if host == 'petafab':
        command = [PACKAGE / 'bin/petafab-workspace', url + '?' + urlencode(dict(rows=count, start=start)), '--fullscreen']
        if args.renderer:
            command.extend(['--renderer', args.renderer])
        if trace:
            command.extend(['--trace', trace, '--perf-report', out / 'native-perf.json',
                            '--page-report', out / 'pages.jsonl'])
    else:
        env.update(PETAFAB_KIT_CONTROL='virtual-list', PETAFAB_LIST_ROWS=str(count), PETAFAB_LIST_START=str(start))
        if getattr(args, 'kit_smoke', False):
            env['WAYLAND_DEBUG'] = 'client'
        command = [args.reference]
    with running(command, env, out / (host + '.log')) as process:
        wait_for(lambda: title in seat.command('swaymsg', '-rt', 'get_tree').decode(),
                 process, f'{host} mapped list')
        seat.sway(f'[title="{title.split(" | ")[0]}"] fullscreen enable')
        def painted():
            path = out / (host + '-initial.png')
            seat.shot(path)
            pixels = crop(path, CROP)
            return sum(v < 200 for v in pixels) > 25 and sum(v > 235 for v in pixels) > len(pixels) // 2
        wait_for(painted, process, f'{host} initial row text', 30)
        yield process
        seat.sway(f'[title="{title.split(" | ")[0]}"] kill')
        status = process.wait(timeout=20)
        if status:
            raise RuntimeError(f'{host} exited with status {status}')


def edit(seat):
    seat.click(48, 30)
    seat.key('-M', 'ctrl', '-k', 'a', '-m', 'ctrl', '-d', '15', 'Retained draft')


def trace_frame(trace, process, offset):
    def read():
        if not trace.is_file():
            return None
        records = [line for line in trace.read_bytes().splitlines(keepends=True) if line.endswith(b'\n')]
        if records:
            frame = json.loads(records[-1])
            if frame.get('error'):
                raise ValueError(frame['error'])
            panes = frame.get('scrollPanes')
            if panes and panes[0]['w'] == 616 and panes[0]['offset'] == offset:
                return frame
        return None
    return wait_for(read, process, f'prepared pane at pixel {offset}', 20)


def verify(args, seat, out):
    trace = out / 'native.jsonl'
    trace.write_text('')
    start = 50000
    origin = start * 48
    with open_pane(args, seat, out, 'petafab', 100000, start, trace) as app:
        first = trace_frame(trace, app, origin)
        def field(frame, name):
            return next(i for i in frame['items'] if i.get('kind') == 'input' and i.get('label') == name)
        edited = field(first, f'Row {start+1}')
        key = edited['id']
        if edited['value'] != f'Row {start+1}':
            raise ValueError('Unexpected initial row')
        edit(seat)
        seat.key('-M', 'shift', *(['-k', 'Left'] * 5), '-m', 'shift')
        seat.shot(out / 'selected.png')
        seat.key('-k', 'Page_Down')
        away = trace_frame(trace, app, origin + 240)
        if key in {item['id'] for item in away['items']} or away['event'].get('drafts', {}).get(key) != 'Retained draft':
            raise ValueError('Edited row did not unmount with its original draft')
        seat.shot(out / 'away.png')
        # Force an eviction from the four-window cache before returning.
        for step in range(2, 6):
            seat.key('-k', 'Page_Down')
            trace_frame(trace, app, origin + step * 240)
        for step in range(4, -1, -1):
            seat.key('-k', 'Page_Up')
            trace_frame(trace, app, origin + step * 240)
        back = trace_frame(trace, app, origin)
        if field(back, edited['label'])['value'] != 'Retained draft':
            raise ValueError('Wrong draft on remount')
        pages = [json.loads(line) for line in (out / 'pages.jsonl').read_text().splitlines()]
        if pages[-1]['offset'] != origin or pages[-1]['cacheHit']:
            raise ValueError('Returned row must be prepared again after eviction')
        seat.shot(out / 'returned.png')
        # No click or focus command between returning and replacing the selection.
        seat.key('note', '-s', '100', '-k', 'Page_Down')
        confirmed = trace_frame(trace, app, origin + 240)
        if confirmed['event'].get('drafts', {}).get(key) != 'Retained note':
            raise ValueError('Focus or the selected range did not survive the round trip')
        seat.key('-k', 'Page_Up')
        trace_frame(trace, app, origin)
        seat.wheel('down', 64, 32)
        partial = trace_frame(trace, app, origin + 24)
        time.sleep(.15)
        shot = out / 'partial.png'
        seat.shot(shot)
        pane = partial['scrollPanes'][0]
        x, y, w, h = (round(pane[k]) for k in ('x', 'y', 'w', 'h'))
        for band in ((x, y-8, w, 8), (x, y+h, w, 8)):
            if min(crop(shot, band)) != 255:
                raise ValueError(f'An overscanned row painted outside the viewport at {band}')
        for band in ((x, y, 160, 9), (x, y+h-16, 160, 16)):
            if min(crop(shot, band)) >= 245:
                raise ValueError(f'No partial row visible inside the viewport at {band}')
        seat.wheel('up', 64, 32)
        restored = trace_frame(trace, app, origin)
        if field(restored, edited['label'])['value'] != 'Retained note':
            raise ValueError('Wheel changed retained draft')
        if args.local_pin:
            pages = [json.loads(line) for line in (out / 'pages.jsonl').read_text().splitlines()]
            if (any(p['pageSource'] != 'local-pin' or p['pageFetchNs'] != 0 for p in pages)
                    or len({p['recipePin'] for p in pages}) != 1
                    or not any(not p['cacheHit'] and p['localRecipeNs'] > 0 for p in pages)):
                raise ValueError('Evicted rows must be rebuilt from the same local recipe')
        observed = [first, away, back, partial]
        for f in observed:
            offset = f['scrollPanes'][0]['offset']
            inputs = [i for i in f['items'] if i['kind'] == 'input']
            expected = range(max(0, offset // 48 - 2), min(100000, math.ceil((offset + h) / 48) + 2))
            if [i['label'] for i in inputs] != [f'Row {j + 1}' for j in expected]:
                raise ValueError('Prepared rows differ from full fixed-pitch layout')
            for i, index in zip(inputs, expected):
                if abs(i['y'] - (index * 48 - offset + edited['y'])) > .01:
                    raise ValueError('Prepared row moved from its full-layout origin')
        write_json(out / 'verification.json', dict(count=100000, edited=edited['label'], initial=edited['value'],
                   draftOnReturn=field(back, edited['label'])['value'], replacement=field(restored, edited['label'])['value'],
                   absentWhileAway=True, reloadedAfterCacheEviction=True, halfPitchWheel=24, clippedBandsChecked=2, offsets=[f['scrollPanes'][0]['offset'] for f in observed],
                   mountedRows=[sum(i['kind']=='input' for i in f['items']) for f in observed]))

    perf = json.loads((out / 'native-perf.json').read_text())
    if not perf['clean_exit'] or any(perf['ipc'].values()):
        raise ValueError('Expected a clean native workspace with no scene IPC')


def score(args, seat, out, host, count, start):
    with open_pane(args, seat, out, host, count, start) as app:
        before = crop(out / (host + '-initial.png'), CROP)
        edit(seat)
        def changed():
            path = out / (host + '-draft.png')
            seat.shot(path)
            return stable_change(before, crop(path, CROP))
        wait_for(changed, app, f'{host} visible draft', 10)
        measure_capture(seat.env, 'swaymsg', args.probe, CROP, args.pairs, args.warmups,
                        out / (host + '-capture.json'), '--page')
        # Skip the already-visited next page, then read only first visits.
        steps = min(16, (count - start) // 5 - 2)
        measure_capture(seat.env, 'swaymsg', args.probe, (16,16,140,220), steps, 1,
                        out / (host + '-forward.json'), '--page-forward')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('url', help='URL of the published /virtual-ledger mount')
    p.add_argument('out', type=Path)
    p.add_argument('--verify', action='store_true', help='check retained focus, draft, row origins and clipped pixels')
    p.add_argument('--local-pin', action='store_true', help='audit origin access and require local recipe evaluation')
    p.add_argument('--reference', type=Path)
    p.add_argument('--renderer', type=Path, help='select the Petafab binary for a matched before/after run')
    p.add_argument('--probe', type=Path, required=True, help='headless keyboard, pointer and capture probe')
    p.add_argument('--sizes', type=int, nargs='+', default=[100, 1000, 10000, 100000])
    p.add_argument('--trials', type=int, default=4)
    p.add_argument('--pairs', type=int, default=40)
    p.add_argument('--warmups', type=int, default=8)
    args = p.parse_args()
    if not (args.verify or args.reference):
        p.error('use --verify and/or --reference')
    if max(args.sizes) > 100000 or min(args.trials, args.pairs) < 1 or args.warmups < 0:
        p.error('expected at most 100000 rows, positive trials and pairs and nonnegative warmups')
    if any(n - n // 2 < 50 for n in args.sizes):
        p.error('the midpoint workload needs at least 50 rows left for a warmup and eight fresh five-row pages')
    args.out.mkdir(exist_ok=True, parents=True)
    with private_seat('sway', 'swaymsg', 240, args.out / 'compositor.log') as env:
        seat = Seat(env, args.probe)
        if args.verify:
            verify(args, seat, args.out)
            print('Offscreen edit, focus, selection, row origins and clipping passed.', flush=True)
        if not args.reference:
            return
        groups = {}
        for run in range(args.trials):
            sizes = args.sizes if run % 2 == 0 else args.sizes[::-1]
            for count in sizes:
                for depth, start in (('front', 0), ('middle', count // 2)):
                    folder = args.out / str(count) / depth / f'trial-{run+1}'
                    folder.mkdir(parents=True, exist_ok=True)
                    kit_first = (run + args.sizes.index(count) + (depth == 'middle')) % 2
                    for host in (('gpui-kit', 'petafab') if kit_first else ('petafab', 'gpui-kit')):
                        score(args, seat, folder, host, count, start)
                    groups.setdefault((count, depth), []).append(folder)
                    print(f'Completed {count} rows / {depth} / trial {run+1}', flush=True)
        report = {}
        for count in args.sizes:
            report[str(count)] = {}
            for depth in ('front', 'middle'):
                trials = groups[count, depth]
                report[str(count)][depth] = dict(
                    revisited=compare(trials, ('down','up')),
                    firstVisit=compare(trials, ('forward',), 'forward'))
        write_json(args.out / 'comparison.json', report)
        from pool_virtual_trials import save
        save(args.out, report)


if __name__ == '__main__':
    main()

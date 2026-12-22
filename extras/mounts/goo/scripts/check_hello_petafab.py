"""Drive the unchanged Hello Grove workspace through SDL on a private headless Wayland seat."""
import argparse
import json
from pathlib import Path
import subprocess
import time

from headless_wayland import measure_capture, private_seat, running, wait_for


LAUNCHER = Path(__file__).resolve().parents[1] / 'bin/petafab-workspace'
REPLACEMENT = 'One note, two hosts.'


def matching(items, **fields):
    return next((item for item in items if all(item.get(k) == v for k, v in fields.items())), None)


def check_save(editor, action, lede):
    # Asynchronous saves settle on a ready event. The admitted form contains
    # both inputs, including the seed of the unchanged field.
    form, receipt = action['form'], action['receipt']
    inputs = {key: value for key, value in form.items() if key.startswith('input:')}
    if inputs != {'input:/sys/content': REPLACEMENT, 'input:/sys/lede': lede}:
        raise ValueError('Save must change only Content and preserve the original Lede')
    snapshot = editor['snapshot']
    if form['view'] != editor['view'] or form['target'] != snapshot['subject'] or receipt['subject'] != form['target']:
        raise ValueError('Save did not address the selected editor and note')
    for key in ('expected', 'displayed', 'publication'):
        if form[key] != snapshot[key]:
            raise ValueError(f'Save did not use the mounted {key}')
    for key in ('expected', 'displayed'):
        if int(receipt[key]) != int(form[key]) + 1:
            raise ValueError(f'Save did not advance {key} once')


def run(args, env):
    def command(*cmd):
        return subprocess.check_output(cmd, env=env)

    def keyboard(*args):
        # Each wtype client attaches and removes a virtual keyboard. Let SDL
        # acquire the seat before its first event and drain it before removal.
        command('wtype', '-s', '400', *args, '-s', '200')

    def sway(command_line):
        replies = json.loads(command(args.swaymsg, '-r', command_line))
        if not all(reply.get('success') for reply in replies):
            raise RuntimeError(replies)

    def measure(crop):
        measure_capture(env, args.swaymsg, args.probe, crop, args.pairs, args.warmups,
                        args.out / 'petafab-capture.json')

    for name in (('native',) if args.measure_only else ('native', 'reopened')):
        trace = args.out / (name + '.jsonl')
        trace.write_text('')
        flags = ['--renderer', args.renderer] if args.renderer else []
        if args.perf:
            flags.extend(['--perf-report', args.out / (name + '-perf.json')])
        with running([LAUNCHER, args.url, '--trace', trace, '--fullscreen', *flags],
                     env, args.out / (name + '.log')) as app:
            def scene(predicate, description):
                def read():
                    if not trace.exists():
                        return None
                    with trace.open('rb') as stream:
                        last = next((line for line in reversed(stream.readlines()) if line.endswith(b'\n')), None)
                    if last is None:
                        return None
                    frame = json.loads(last)
                    if frame.get('error'):
                        raise RuntimeError(frame['error'])
                    return predicate(frame)
                return wait_for(read, app, description)

            def find(**fields):
                return scene(lambda s: matching(s['items'], **fields), str(fields))

            focused = None

            def visit(item, activate=False):
                nonlocal focused
                order = scene(lambda s: [i['id'] for i in s['items'] if i.get('action')], 'focus order')
                start = order.index(focused) if focused in order else -1
                steps = (order.index(item['id']) - start) % len(order)
                if start == -1 and steps == 0:
                    steps = len(order)
                keys = ['-k', 'Tab', '-s', '80'] * steps + (['-k', 'Return'] if activate else [])
                if keys:
                    keyboard(*keys)
                focused = item['id']

            def capture(stage):
                # The trace records the reply; wait for the compositor to latch it.
                time.sleep(.25)
                command('grim', '-o', 'HEADLESS-1', str(args.out / (name + '-' + stage + '.png')))

            row = find(kind='text', label='First note')
            member = scene(lambda s: next(i for i in s['items'] if i['kind'] == 'member'
                           and i['y'] <= row['y'] < i['y'] + i['h']), 'first note member')
            wait_for(lambda: 'Petafab | Goo workspace' in command(
                args.swaymsg, '-r', '-t', 'get_tree').decode(), app, 'mapped native window')
            visit(member, activate=True)
            edit = find(kind='button', label='Edit')
            expected = REPLACEMENT if name == 'reopened' else 'Hello from Grove.'
            if not args.measure_only:
                find(kind='text', label=expected)
            capture('read')
            if name == 'native':
                visit(edit, activate=True)
                field = find(kind='input', label='Content')
                if not args.measure_only and field.get('value') != expected:
                    raise ValueError('unexpected initial Content')
                lede = find(kind='input', label='Lede', value='First note')
                capture('editing')
                visit(field)
                if args.probe:
                    keyboard('-M', 'ctrl', '-k', 'a', '-m', 'ctrl', '-k', 'BackSpace')
                    crop = (round(field['x']) + 5, round(field['y']) + 5, 40, round(field['h']) - 10)
                    measure(crop)
                if not args.measure_only:
                    editor = scene(lambda s: next((v['bundle'] for v in s['surfaces']
                                   if field['id'].startswith(v['owner'] + ':')), None), 'mounted editor')
                    keyboard('-M', 'ctrl', '-k', 'a', '-m', 'ctrl', '-s', '100', '-d', '35', REPLACEMENT)
                    capture('typed')
                    visit(find(kind='button', label='Save and read'), activate=True)
                    saved = scene(lambda s: s if (s.get('action') or {}).get('status') == 200 else None,
                                  'admitted save receipt')
                    check_save(editor, saved['action'], lede['value'])
                    find(kind='text', label='Saved.')
                    find(kind='text', label=REPLACEMENT)
                    find(kind='button', label='Edit')
                    capture('saved')
            sway('[title="^Petafab.*"] kill')
            if app.wait(timeout=15):
                raise RuntimeError(f'{name} renderer failed')
        if args.perf:
            perf = json.loads((args.out / (name + '-perf.json')).read_text())
            if not perf['clean_exit'] or any(perf['ipc'].values()):
                raise ValueError('Expected a clean native workspace with no scene IPC')
        if any(json.loads(line)['event']['type'] == 'input' for line in trace.read_text().splitlines()):
            raise RuntimeError('a local edit made a worker request')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('url', help='disposable Hello Grove workspace with its original note')
    parser.add_argument('out', type=Path)
    parser.add_argument('--sway', default='sway')
    parser.add_argument('--swaymsg', default='swaymsg')
    parser.add_argument('--renderer', type=Path)
    parser.add_argument('--perf', action='store_true', help='collect per-process native performance reports')
    parser.add_argument('--probe', type=Path, help='Wayland compositor capture benchmark executable')
    parser.add_argument('--pairs', type=int, default=100)
    parser.add_argument('--warmups', type=int, default=10)
    parser.add_argument('--hz', type=int, default=60)
    parser.add_argument('--measure-only', action='store_true', help='close the measured draft without saving')
    args = parser.parse_args()
    if args.measure_only and not args.probe:
        parser.error('--measure-only requires --probe')
    if min(args.pairs, args.hz) <= 0 or args.warmups < 0:
        parser.error('expected positive pairs and refresh rate and nonnegative warmups')
    args.out.mkdir(parents=True, exist_ok=True)
    with private_seat(args.sway, args.swaymsg, args.hz, args.out / 'native-compositor.log') as env:
        run(args, env)
    print('Input measurement complete.' if args.measure_only else
          'Native selection, local edits, guarded save, and fresh-process record read passed.')


if __name__ == '__main__':
    main()

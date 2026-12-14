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

    def measure(label, crop):
        measure_capture(env, args.swaymsg, args.probe, crop, args.pairs, args.warmups,
                        args.out / (label + '-capture.json'))

    def measure_reference():
        with running([args.reference], env, args.out / 'gpui-kit.log') as app:
            wait_for(lambda: 'Kit input benchmark' in command(args.swaymsg, '-rt', 'get_tree').decode(),
                     app, 'mapped GPUI Kit reference')
            sway('[title="^Kit input benchmark$"] fullscreen enable')
            keyboard('-M', 'ctrl', '-k', 'a', '-m', 'ctrl', '-k', 'BackSpace')
            measure('gpui-kit', args.reference_crop)
            command('grim', '-o', 'HEADLESS-1', str(args.out / 'gpui-kit.png'))
            sway('[title="^Kit input benchmark$"] kill')

    if args.reference_first:
        measure_reference()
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
                find(kind='input', label='Lede', value='First note')
                capture('editing')
                visit(field)
                if args.probe:
                    keyboard('-M', 'ctrl', '-k', 'a', '-m', 'ctrl', '-k', 'BackSpace')
                    crop = (round(field['x']) + 5, round(field['y']) + 5, 40, round(field['h']) - 10)
                    measure('petafab', crop)
                if not args.measure_only:
                    keyboard('-M', 'ctrl', '-k', 'a', '-m', 'ctrl', '-s', '100', '-d', '35', REPLACEMENT)
                    capture('typed')
                    visit(find(kind='button', label='Save and read'), activate=True)
                    saved = scene(lambda s: s if (s.get('action') or {}).get('status') == 200 else None,
                                  'admitted save receipt')
                    if saved['event'].get('drafts') != {field['id']: REPLACEMENT}:
                        raise ValueError('Save must carry just the changed Content draft')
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

    if args.reference and not args.reference_first:
        measure_reference()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('url', help='disposable Hello Grove workspace with its original note')
    parser.add_argument('out', type=Path)
    parser.add_argument('--sway', default='sway')
    parser.add_argument('--swaymsg', default='swaymsg')
    parser.add_argument('--renderer', type=Path)
    parser.add_argument('--perf', action='store_true', help='collect per-process native performance reports')
    parser.add_argument('--probe', type=Path, help='Wayland compositor capture benchmark executable')
    parser.add_argument('--reference', type=Path, help='also measure the GPUI Kit input fixture on the same seat')
    parser.add_argument('--reference-crop', type=int, nargs=4, default=(17, 123, 40, 28), metavar=('X', 'Y', 'W', 'H'))
    parser.add_argument('--reference-first', action='store_true', help='run the Kit reference first to balance trial order')
    parser.add_argument('--pairs', type=int, default=100)
    parser.add_argument('--warmups', type=int, default=10)
    parser.add_argument('--hz', type=int, default=60)
    parser.add_argument('--measure-only', action='store_true', help='close the measured draft without saving')
    args = parser.parse_args()
    if (args.reference or args.measure_only) and not args.probe:
        parser.error('--reference and --measure-only require --probe')
    if args.reference_first and not args.reference:
        parser.error('--reference-first requires --reference')
    if min(args.pairs, args.hz) <= 0 or args.warmups < 0:
        parser.error('expected positive pairs and refresh rate and nonnegative warmups')
    args.out.mkdir(parents=True, exist_ok=True)
    with private_seat(args.sway, args.swaymsg, args.hz, args.out / 'native-compositor.log') as env:
        run(args, env)
    print('Input measurement complete.' if args.measure_only else
          'Native selection, local edits, guarded save, and fresh-process record read passed.')


if __name__ == '__main__':
    main()

"""Prepare a Goo slider in Foil, then exercise its Petafab SDL event path headlessly."""
import argparse
from compare_input_trials import compare
from contextlib import contextmanager
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import time

from gui_worker import ROOT, WISP_PRELUDE, wisp_service
from headless_wayland import measure_capture, private_seat, running, wait_for
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from prepared_scene import FONT_DIR, Frame, font_files


def prepare(wisp):
    script = WISP_PRELUDE + """
(define (run ignored)
  (define name "goo_app/gui_tests")
  (define built (src:compile (fixture:files 0 [name]) 0 name))
  (define subject (driver:perc-subject (_1 built)))
  (define fixture (driver:source-entry-val ["goo_gui_tests" "slider_fixture"] subject))
  (Seq (Print (fixture 0)) (Print 10)))
(#run (run 0))
"""
    with wisp_service(wisp, script, []) as query:
        return query(b'')


def project(fixture):
    frame = Frame(None, font_files())
    for node in fixture['display']['nodes']:
        kind = {'input': 'input', 'button': 'invoke'}.get(node['kind'])
        frame.node('fixture', node, {'kind': kind} if kind else None, {}, 12, 12, 'ltr')
    return frame.items


@contextmanager
def native_window(scene, args, env, out, *, renderer=None):
    # Use the renderer's real in-process ABI. The fixture has no event server.
    library = args.out.resolve() / 'slider.so'
    data, receipts = out.resolve() / 'slider.json', out.resolve() / 'receipts.jsonl'
    data.write_text(json.dumps(scene))
    receipts.write_text('')
    if not library.exists() or library.stat().st_mtime < Path(__file__).with_suffix('.cpp').stat().st_mtime:
        libs = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'sdl3'], text=True))
        subprocess.run([os.getenv('CXX', 'c++'), '-std=c++20', '-fPIC', '-shared', '-DGOO_SLIDER_FIXTURE',
                        '-I', args.petafab / 'examples/goo_atlas/shrine', Path(__file__).with_suffix('.cpp'),
                        '-o', library, *libs], check=True)
    def accepted():
        return [json.loads(line) for line in receipts.read_text().splitlines() if line.endswith('}')]
    env = dict(env, PETAFAB_FONT_DIR=str(FONT_DIR), GOO_WINDOW_DRIVER=str(library),
               GOO_FIXTURE=str(data), GOO_RECEIPTS=str(receipts))
    renderer = renderer or args.petafab / 'build-goo/examples/goo_atlas/example_goo_atlas'
    with running([renderer, '--scene', '--fullscreen'], env, out / 'renderer.log') as proc:
        wait_for(lambda: 'Petafab | Goo workspace' in subprocess.check_output(
            [args.swaymsg, '-rt', 'get_tree'], env=env).decode(), proc, 'mapped native workspace')
        yield proc, accepted
        subprocess.run([args.swaymsg, '[title="^Petafab.*"] kill'], env=env, check=True, stdout=subprocess.DEVNULL)
        if proc.wait(timeout=10):
            raise RuntimeError('Native window failed')


def wayland(scene, args):
    slider = next(item for item in scene if item['kind'] == 'slider')
    button = next(item for item in scene if item['kind'] == 'button')
    check = next(item for item in scene if item['kind'] == 'checkbox')
    switch = next(item for item in scene if item['kind'] == 'switch')
    with private_seat(args.sway, args.swaymsg, 60, args.out / 'compositor.log') as env:
        env['PETAFAB_PERF_REPORT'] = str(args.out.resolve() / 'native-perf.json')
        def command(*cmd):
            return subprocess.check_output(cmd, env=env)
        def keyboard(*keys):
            command('wtype', '-s', '400', *(v for key in keys for v in ('-k', key, '-s', '80')), '-s', '150')
        with native_window(scene, args, env, args.out) as (proc, accepted):
            def capture(name):
                time.sleep(.2)
                p = args.out / (name + '.png')
                command('grim', '-o', 'HEADLESS-1', p)
                return p
            def pixel(shot, x, y):
                return command('magick', shot, '-crop', f'1x1+{x}+{y}', '-depth', '8', 'rgb:-').hex()
            inherited = capture('inherited')
            progress = next(i for i in scene if i['kind'] == 'bar')
            assert progress['fillStop'] == .25
            boundary = round(progress['x'] + progress['w'] * .25)
            middle = round(progress['y'] + progress['h'] / 2)
            colors = [pixel(inherited, boundary + dx, middle) for dx in (-1, 1)]
            expected = [progress[k].lstrip('#').lower() for k in ('fill', 'endFill')]
            assert colors == expected, (boundary, middle, colors, expected)
            print('Progress pixels across the 25% boundary:', colors, flush=True)
            keyboard('Tab', 'End')
            changed = capture('explicit')
            thumb = (round(slider['x'] + slider['w'] - 7), round(slider['y'] + slider['h'] / 2))
            assert pixel(changed, *thumb) != pixel(inherited, *thumb), 'Slider thumb did not move on screen'
            keyboard('Tab', 'Return')
            wait_for(lambda: accepted() == [{slider['id']: str(slider['maximum'])}], proc, 'flushed slider draft')
            keyboard('Tab', 'space', 'Tab', 'space')
            toggled = capture('toggled')
            # Both marks change before any operation crosses the worker socket.
            for control, dx, dy in ((check, 8, -5), (switch, 22, 0)):
                xy = round(control['x'] + dx), round(control['y'] + control['h'] / 2 + dy)
                assert pixel(toggled, *xy) != pixel(changed, *xy), (control['kind'], xy)
            assert len(accepted()) == 1
            keyboard('Tab', 'Tab', 'Return')
            wait_for(lambda: len(accepted()) == 2, proc, 'flushed checkbox and switch drafts')
            assert accepted()[1] == {check['id']: 'true', switch['id']: 'false'}



def checkbox_trial(scene, args, env, out, kit_first):
    checkbox = next(item for item in scene if item['kind'] == 'checkbox')
    crop = (round(checkbox['x']) + 6, round(checkbox['y'] + checkbox['h'] / 2) - 6, 12, 12)
    env = dict(env, PETAFAB_FONT_DIR=str(FONT_DIR), PETAFAB_KIT_CONTROL='checkbox')
    env.pop('PETAFAB_PERF_REPORT', None)

    def command(*cmd):
        return subprocess.check_output(cmd, env=env)

    def keys(*names):
        command('wtype', '-s', '300', *(v for name in names for v in ('-k', name, '-s', '70')), '-s', '150')

    def measure(label, region):
        x, y, w, h = region
        def capture(state):
            time.sleep(.25)
            shot = out / f'{label}-{state}.png'
            command('grim', '-o', 'HEADLESS-1', shot)
            return command('magick', shot, '-crop', f'{w}x{h}+{x}+{y}', '-depth', '8', 'rgb:-')
        empty = capture('unchecked')
        keys('space')
        checked = capture('checked')
        keys('space')
        restored = capture('restored')
        if empty != restored:
            raise RuntimeError(f'{label}: unchecked baseline changed after toggle')
        columns = sum(any(sum(abs(empty[i+c] - checked[i+c]) for c in range(3)) >= 60
                          for i in range(3*col, 3*w*h, 3*w)) for col in range(w))
        if columns < 5:
            raise RuntimeError(f'{label}: checkbox did not change enough visible columns at {region} ({columns})')
        measure_capture(env, args.swaymsg, args.toggle_probe, region, args.pairs, args.warmups,
                        out / (label + '-capture.json'), '--toggle')

    def native():
        with native_window(scene, args, env, out) as (_, accepted):
            available = [item['id'] for item in scene if item.get('action') and item.get('enabled', True)]
            keys(*(['Tab'] * (available.index(checkbox['id']) + 1)))
            measure('petafab', crop)
            if accepted():
                raise RuntimeError('toggling the local checkbox submitted a write')

    def kit():
        with running([args.kit_reference], env, out / 'gpui-kit.log') as proc:
            wait_for(lambda: b'Kit input benchmark' in command(args.swaymsg, '-rt', 'get_tree'), proc, 'GPUI checkbox window')
            command(args.swaymsg, '[title="^Kit input benchmark$"] fullscreen enable')
            keys('Tab')
            measure('gpui-kit', (*args.kit_crop, crop[2], crop[3]))
            command(args.swaymsg, '[title="^Kit input benchmark$"] kill')
    for run in ((kit, native) if kit_first else (native, kit)):
        run()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--wisp', default=os.getenv('WISP', 'wisp'))
    parser.add_argument('--petafab', type=Path, default=ROOT.parent / 'NoGraphicsAPI')
    parser.add_argument('--out', type=Path, help='also save the actual display, HTML and native scene for inspection')
    parser.add_argument('--wayland', action='store_true', help='also capture the SDL/Vulkan result on a private seat')
    parser.add_argument('--sway', default='sway')
    parser.add_argument('--swaymsg', default='swaymsg')
    parser.add_argument('--toggle-probe', type=Path, help='benchmark focused checkbox Space on/off using headless compositor capture')
    parser.add_argument('--kit-reference', type=Path, help='GPUI Kit checkbox benchmark binary')
    parser.add_argument('--kit-crop', type=int, nargs=2, default=(18, 150), metavar=('X','Y'))
    parser.add_argument('--pairs', type=int, default=100)
    parser.add_argument('--warmups', type=int, default=12)
    parser.add_argument('--trials', type=int, default=1)
    parser.add_argument('--hz', type=int, default=240)
    parser.add_argument('--kit-first', action='store_true', help='start the first trial with Kit and alternate thereafter')
    parser.add_argument('--prepared-fixture', type=Path, help='reuse the output of a previous Foil preparation')
    args = parser.parse_args()
    if bool(args.toggle_probe) != bool(args.kit_reference):
        parser.error('a matched comparison needs --toggle-probe and --kit-reference')
    if args.toggle_probe and (not args.out or min(args.pairs, args.trials, args.hz) <= 0 or args.warmups < 0):
        parser.error('a matched comparison needs --out, positive pairs/trials/Hz and nonnegative warmups')

    if args.wayland and not args.out:
        parser.error('--wayland needs --out for the compositor captures')
    fixture = json.loads(args.prepared_fixture.read_text()) if args.prepared_fixture else prepare(args.wisp)
    assert fixture['checks'] > 0 and not fixture['failed'], fixture['failed']
    print(f"Passed {fixture['checks']} Foil GUI model and component checks.", flush=True)
    if 'mixed' in fixture:
        mixed = fixture['mixed']
        frame = Frame(None, font_files())
        bindings = {binding['id']: binding for binding in mixed['controls']}
        for node in mixed['display']['nodes']:
            frame.node('fixture', node, bindings.get(node['id']), {}, 0, 0, 'ltr')
        parent = next(item for item in frame.items if item['label'] == 'All files')
        locked = next(item for item in frame.items if item['label'] == 'Locked')
        assert parent['kind'] == 'checkbox' and parent['value'] == 'mixed' and parent['id'] in frame.targets
        assert locked['value'] == 'true' and not locked['enabled'] and locked['id'] not in frame.targets
    assert fixture['display']['nodes'][1]['semantics'] == {
        'version': 1, 'role': 'slider', 'label': 'Corner radius', 'value': '',
        'editable': True, 'multiline': False, 'range': {'minimum': 0, 'maximum': 12, 'value': 0}}
    scene = project(fixture)
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        (args.out / 'fixture.json').write_text(json.dumps(fixture))
        (args.out / 'scene.json').write_text(json.dumps(scene))
    if args.toggle_probe:
        directories = []
        for i in range(args.trials):
            out = args.out / f'trial-{i + 1}'
            out.mkdir(exist_ok=True)
            kit_first = args.kit_first != (i % 2 == 1)
            print(f'{out.name}: {"Kit" if kit_first else "Petafab"} first', flush=True)
            with private_seat(args.sway, args.swaymsg, args.hz, out / 'compositor.log') as env:
                checkbox_trial(scene, args, env, out, kit_first)
            directories.append(out)
        report = compare(directories, ('check','uncheck'))
        report['first_host'] = 'gpui-kit' if args.kit_first else 'petafab'
        (args.out / 'checkbox-summary.json').write_text(json.dumps(report, indent=2) + '\n')
        print(json.dumps(report, indent=2))
        return
    with tempfile.TemporaryDirectory(prefix='petafab-slider-') as temp:
        exe = Path(temp) / 'check'
        libs = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'sdl3'], text=True))
        subprocess.run([os.getenv('CXX', 'c++'), '-std=c++20', '-O2', '-I', args.petafab / 'include',
                        '-I', args.petafab / 'examples/goo_atlas/shrine', Path(__file__).with_suffix('.cpp'),
                        '-o', exe, *libs], check=True)
        subprocess.run([exe], input=json.dumps(scene), text=True, check=True)
    if args.wayland:
        wayland(scene, args)
    print('Foil slider, checkbox and switch passed native SDL keyboard, pointer, draft and disabled checks.')


if __name__ == '__main__':
    main()

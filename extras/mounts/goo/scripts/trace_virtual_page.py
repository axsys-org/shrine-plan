"""Correlate fresh 100k-ledger Page Downs on a private Wayland output."""
import argparse
from pathlib import Path

from check_virtual_pane import CROP, Seat, crop, edit, open_pane, stable_change
from headless_wayland import measure_capture, private_seat, wait_for


def trace_page(args, env, out, host, start):
    env = dict(env, PETAFAB_PRESENT_LIBRARY=str(args.presentation_library.resolve(strict=True)),
               PETAFAB_PAGE_TRACE=str(out / 'native.jsonl'), PETAFAB_PRESENT_TRACE=str(out / 'present.jsonl'))
    if host == 'petafab':
        env['PETAFAB_PAGE_REPORT'] = str(out / 'worker.jsonl')
    seat = Seat(env, args.probe)
    with open_pane(args, seat, out, host, 100000, start) as process:
        before = crop(out / (host + '-initial.png'), CROP)
        edit(seat)

        def painted_draft():
            shot = out / 'draft.png'
            seat.shot(shot)
            return stable_change(before, crop(shot, CROP))

        wait_for(painted_draft, process, 'visible draft', 10)
        probe_env = dict(seat.env, PETAFAB_PROBE_TRACE=str(out / 'probe.jsonl'))
        name, mode = (('input-present.json', '--page-present-only') if args.present_only
                      else ('capture.json', '--page-forward'))
        if getattr(args, 'paced_240', False):
            name, mode = 'paced.json', '--page-paced-240'
        measure_capture(probe_env, 'swaymsg', args.probe, (16, 16, 140, 220), args.steps, 1,
                        out / name, mode)
        if getattr(args, 'kit_smoke', False):
            seat.shot(out / 'final.png')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('url')
    p.add_argument('out', type=Path, help='new directory for this diagnostic run')
    p.add_argument('--renderer', type=Path)
    p.add_argument('--probe', type=Path, required=True)
    p.add_argument('--presentation-library', type=Path, required=True)
    p.add_argument('--steps', type=int, default=64)
    p.add_argument('--start-index', type=int, default=50000)
    p.add_argument('--present-only', action='store_true',
                   help='measure surface presentation with screencopy disabled during the key sequence')
    p.add_argument('--compositor-library', type=Path, help='enable private Sway phase tracing')
    p.add_argument('--wlroots-library', type=Path, help='load and verify this wlroots build in the private compositor')
    p.add_argument('--paced-240', action='store_true', help='offer fresh keys at absolute 240 Hz deadlines')
    args = p.parse_args()
    if (args.steps < 1 or args.start_index < 0
            or args.start_index + 5 * (args.steps + 1) + 5 > 100000):
        p.error('steps would leave the 100k ledger')
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=False)
    args.local_pin = True
    with private_seat('sway', 'swaymsg', 240, args.out / 'compositor.log',
                      compositor_library=args.compositor_library, wlroots_library=args.wlroots_library) as env:
        trace_page(args, env, args.out, 'petafab', args.start_index)


if __name__ == '__main__':
    main()

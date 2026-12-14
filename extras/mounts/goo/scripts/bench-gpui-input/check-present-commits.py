"""Verify the first Kit surface commit after each traced paint attached a damaged buffer."""
import argparse
import json
from pathlib import Path
import re


def verify(log, page_log, count):
    pages = [json.loads(line) for line in page_log.read_text().splitlines()]
    expected = list(range(1, count + 1))
    if [page['seq'] for page in pages] != expected:
        raise ValueError('Expected a contiguous sequence of marked paints')
    lines = log.read_text().splitlines()
    markers = []
    for index, line in enumerate(lines):
        mark = re.fullmatch(r'page-feedback seq=(\d+) surface=(\d+) feedback=(\d+)', line)
        if mark:
            markers.append((index, *map(int, mark.groups())))
    if [m[1] for m in markers] != expected:
        raise ValueError('Missing protocol request identities. Enable WAYLAND_DEBUG=client on Kit.')

    results = []
    for index, seq, surface, feedback in markers:
        request = re.compile(r'-> wp_presentation[@#]\d+\.feedback\(wl_surface[@#]' + str(surface)
                             + r', new id wp_presentation_feedback[@#]' + str(feedback) + r'\)')
        at = next((i for i in range(index-1, -1, -1) if request.search(lines[i])), None)
        if at is None:
            raise ValueError(f'No matching wp_presentation request for page {seq}')
        surface_request = re.compile(r'-> wl_surface[@#]' + str(surface) + r'\.(\w+)\((.*)\)')
        buffer = None
        damage = False
        for line in lines[at+1:]:
            event = surface_request.search(line)
            if not event:
                continue
            method, args = event.groups()
            if method == 'attach':
                attached = re.match(r'wl_buffer[@#](\d+),', args)
                buffer = int(attached[1]) if attached else None
            elif method in ('damage', 'damage_buffer'):
                damage = True
            elif method == 'commit':
                if not buffer or not damage:
                    raise ValueError(f'Feedback for page {seq} targeted a commit without fresh damaged content')
                frame=pages[seq-1]
                results.append(dict(seq=seq,surface=surface,buffer=buffer,feedback=feedback,
                                    **{k:frame[k] for k in ('offset','before','after') if k in frame}))
                break
        else:
            raise ValueError(f'No commit on the target surface for page {seq}')
    return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('page_trace', type=Path)
    parser.add_argument('expected_keys', type=int, help='include the warmup key')
    args = parser.parse_args()
    print(json.dumps(verify(args.log, args.page_trace, args.expected_keys), indent=2))

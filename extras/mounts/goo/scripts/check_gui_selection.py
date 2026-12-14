"""Check retained GUI replies against full Foil snapshots, without a window."""
import argparse
import os
import shutil
import struct

from gui_worker import MAX_FIELDS, encode, encode_update, evaluator


def verify_delta(before, after, expected):
    packet = encode_update(before, after)
    assert struct.unpack_from('<III', packet) == (0, after['focus'], len(expected))
    changes = list(struct.iter_unpack('<III', packet[12:]))
    assert changes == expected
    fields = [field.copy() for field in before['fields']]
    for i, caret, anchor in changes:
        fields[i].update(caret=caret, anchor=anchor)
    restored = dict(before, fields=fields, focus=after['focus'])
    assert encode(restored) == encode(after)
    return len(packet)


def field_packets(query):
    # The normal binary reader consumes byte ranges across both soft wraps and
    # explicit newlines. Cover empty fields, empty rows, and escaped payloads.
    edits = [
        (), ('insert', 'upper', 0, b'x'), ('backspace', 'upper'),
        ('select-all', 'upper'), ('delete', 'upper'),
        ('insert', 'upper', 0, b'\n'), ('insert', 'upper', 0, b'\n"edge"\\\n'),
        ('insert', 'upper', 0, b'xxxxxxxxxxxxxxxxxxxxx\n\n'),
        ('focus', 'lower', 2), ('extend', 'lower', 5), ('insert', 'lower', 0, b'Q'),
    ]
    packets = []
    for edit in edits:
        view = query(*edit)
        packets.append(bytes(encode(view)))
        if edit == ('insert', 'upper', 0, b'\n'):
            node = next(node for node in view['display']['nodes'] if node['id'] == 'upper')
            assert [line['text'] for line in node['lines']] == ['', '']
    return packets


def check(query):
    initial = query()
    caret = query('focus', 'lower', 2)
    size = verify_delta(initial, caret, [(1, 2, 2)])
    selected = query('extend', 'lower', 5)
    verify_delta(caret, selected, [(1, 5, 2)])
    top = query('tab')
    verify_delta(selected, top, [])
    same = query('focus', 'upper', top['fields'][0]['caret'])
    verify_delta(top, same, [])
    wrapped = query('insert', 'upper', text=b'x')
    previous = {n['id']: n for n in initial['display']['nodes']}
    updated = {n['id']: n for n in wrapped['display']['nodes']}
    assert len(updated['upper']['lines']) == len(previous['upper']['lines']) + 1
    assert updated['lower']['box']['y'] > previous['lower']['box']['y']
    assert encode_update(same, wrapped) == encode(wrapped)
    restored = query('backspace', 'upper')
    assert restored['display'] == initial['display']
    assert encode_update(wrapped, restored) == encode(restored)
    print(f"Two-field selection: {len(encode(caret))} bytes full, {size} retained. Focus-only: 12 bytes.")

    # Exercise custom app updates that change *inactive* selections, including
    # both ends of a full-size column. All old fields reference real Goo geometry.
    base = initial['fields'][1]
    fields = [dict(base, id=f'f{i}') for i in range(MAX_FIELDS)]
    node = previous[base['id']]
    nodes = [dict(node, id=f['id']) for f in fields]
    column = dict(focus=0, fields=fields, display=dict(initial['display'], nodes=nodes))
    next_fields = fields.copy()
    next_fields[-1] = dict(base, id=fields[-1]['id'], caret=1, anchor=4)
    changed = dict(column, fields=next_fields)
    verify_delta(column, changed, [(MAX_FIELDS - 1, 1, 4)])
    next_fields[0] = dict(fields[0], caret=0, anchor=2)
    verify_delta(column, changed, [(0, 0, 2), (MAX_FIELDS - 1, 1, 4)])
    print(f"{MAX_FIELDS}-field transport fixture: {len(encode(column))} bytes full, 24 bytes for one changed selection.")


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--wisp', default=os.getenv('WISP') or shutil.which('wisp'))
    args = parser.parse_args()
    if not args.wisp:
        parser.error('supply WISP or --wisp')
    app = (args.wisp, 160, 'goo_app/gui_demo', 'goo_gui_demo', [])
    with evaluator(*app, full_projection=True) as oracle:
        expected = field_packets(oracle)
    with evaluator(*app) as query:
        check(query)
        assert field_packets(query) == expected
        print(f"{len(expected)} native frames match complete portable snapshots byte for byte.")

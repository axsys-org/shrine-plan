"""Serve an ordered Foil GUI model and its prepared Goo geometry to Petafab."""
import argparse
import contextlib
import json
import os
from pathlib import Path
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[4]
sys.path[:0] = [str(ROOT / 'x'), str(ROOT / 'extras/x')]
import test_runner
from fixture_sources import materialize

# The pipe carries length-prefixed little-endian packets. Input can return short.
# A Foil state stays in the evaluator across edits. Every I starts from initial.
WISP_PRELUDE = """
(#bind std (#module std))
(#import std)
(#bind opt (#module plangrm))
(Install opt:compileP6)
(#bind src (#module foil-source))
(#bind fixture (#module foil-test-context))
(#bind driver (#module foil-new-env))
(#bind reef (#module reef))
(define (readn n)
  (define chunk (Input n))
  (define size (Div (Dec (Bits chunk)) 8))
  (If (Eq size 0) (Throw "GUI input closed")
    (Add (reef:bignat-to-text chunk)
         (If (Eq size n) 0 (Lsh (readn (Sub n size)) (Mul size 8))))))
"""

SERVICE = WISP_PRELUDE + """
(define (serve init dispatch snapshot changes state)
  (define req (readn (readn 2)))
  (define pos (Mod req 65536))
  (define opbits (Mul 8 (Mod (Rsh req 16) 256)))
  (define idbits (Mul 8 (Mod (Rsh req 24) 256)))
  (define args (Rsh req 32))
  (define op (Mod args (Lsh 1 opbits)))
  (define remaining (Rsh args opbits))
  (define id (Mod remaining (Lsh 1 idbits)))
  (define text (Rsh remaining idbits))
  (define next (If op (dispatch state op id pos text) init))
  (define response (If op (changes state next WIDTH_NAT) (snapshot next WIDTH_NAT)))
  (Seq (Print response) (Seq (Print 10) (serve init dispatch snapshot changes next))))
(define (run ignored)
  (define name APP_MODULE)
  (define built (src:compile (fixture:files 0 [name]) 0 name))
  (define subject (driver:perc-subject (_1 built)))
  (define init (driver:source-entry-val [APP_NAMESPACE "initial"] subject))
  (define dispatch (driver:source-entry-val UPDATE_ENTRY subject))
  (define snapshot (driver:source-entry-val ["goo_gui" SNAPSHOT_ENTRY] subject))
  (define changes CHANGE_ENTRY)
  (serve init dispatch snapshot changes init))
(#run (run 0))
"""

MAX_FIELDS = 256
MAX_BYTES = 4096
OPS = {'focus', 'extend', 'insert', 'backspace', 'delete', 'tab', 'backtab',
       'left', 'right', 'shift-left', 'shift-right', 'home', 'end', 'select-all',
       'select-word', 'word-left', 'word-right', 'shift-word-left', 'shift-word-right',
       'delete-word-left', 'delete-word-right'}


def require(condition, message):
    if not condition:
        raise ValueError(message)


@contextlib.contextmanager
def wisp_service(wisp, script, mounts):
    with tempfile.TemporaryDirectory(prefix='goo-gui-') as directory:
        work = Path(directory)
        materialize(ROOT, ROOT / 'extras', work / 'src', {'goo', 'goo-paint', *mounts}, native_tests=True)
        test_runner.copy_template(test_runner.stage(wisp, False, 300), work / 'snap')
        (work / 'src/gui.rvr').write_text(script)
        with (work / 'wisp.log').open('w+b') as log, subprocess.Popen(
                [wisp, '--file-root', str(work / 'src'), 'snap', 'root', '_', 'gui.rvr'],
                cwd=work, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log) as proc:
            def exchange(packet):
                proc.stdin.write(packet)
                proc.stdin.flush()
                line = proc.stdout.readline()
                if not line:
                    log.seek(max(0, log.tell() - 3000))
                    raise RuntimeError('GUI evaluator exited: ' + log.read().decode(errors='replace'))
                return json.loads(line)
            try:
                yield exchange
            finally:
                proc.terminate()

@contextlib.contextmanager
def evaluator(wisp, width, module, namespace, mounts, update=None, *, full_projection=False):
    require(re.fullmatch(r'[a-zA-Z_][a-zA-Z_0-9/-]*', module), 'invalid module path')
    require(re.fullmatch(r'[a-zA-Z_][a-zA-Z_0-9]*', namespace), 'invalid namespace')
    require(update is None or re.fullmatch(r'[a-zA-Z_][a-zA-Z_0-9]*', update), 'invalid update entry')
    script = SERVICE.replace('WIDTH_NAT', str(width)).replace('APP_MODULE', json.dumps(module))
    script = script.replace('APP_NAMESPACE', json.dumps(namespace))
    script = script.replace('SNAPSHOT_ENTRY', '"snapshot"' if full_projection else '"native_snapshot"')
    changes = ('(lambda (before after width) (snapshot after width))' if full_projection else
               '(driver:source-entry-val ["goo_gui" "update_frame"] subject)')
    script = script.replace('CHANGE_ENTRY', changes)
    dispatch = f'[{json.dumps(namespace)} {json.dumps(update)}]' if update else '["goo_gui" "dispatch"]'
    with wisp_service(wisp, script.replace('UPDATE_ENTRY', dispatch), mounts) as exchange:
        last = None
        def query(op='', field='', index=0, text=b''):
            nonlocal last
            verb, ident = op.encode('ascii'), field.encode('utf-8')
            payload = struct.pack('<HBB', index, len(verb), len(ident)) + verb + ident + text
            view = exchange(struct.pack('<H', len(payload)) + payload)
            require(isinstance(view, dict), 'Foil could not prepare this field collection')
            if 'display' not in view:
                require(last is not None and op and 'selection' in view, 'incomplete GUI update')
                fields = last['fields'].copy()
                for i, caret, anchor in view['selection']:
                    require(0 <= i < len(fields), 'invalid selection index')
                    fields[i] = dict(fields[i], caret=caret, anchor=anchor)
                view = dict(focus=view['focus'], fields=fields, display=last['display'])
            last = view
            return view
        yield query


def native_text(value):
    return all(byte == 10 or 32 <= byte <= 126 for byte in value)


def color(value):
    require(re.fullmatch(r'#[0-9a-fA-F]{6}', value), 'expected an RGB color')
    return int(value[1:], 16)


def encode(view):
    fields, focus = view['fields'], view['focus']
    require(0 < len(fields) <= MAX_FIELDS and 0 <= focus < len(fields), 'invalid field collection')
    identifiers = [field['id'] for field in fields]
    require(len(set(identifiers)) == len(fields), 'duplicate field ID')
    nodes = {node['id']: node for node in view['display']['nodes']}
    require(all(identifier in nodes and nodes[identifier]['kind'] == 'code' for identifier in identifiers),
            'field ID does not resolve to a prepared code node')
    result = bytearray(struct.pack('<II', len(fields), focus))
    for field in fields:
        identifier = field['id'].encode()
        node = nodes[field['id']]
        text = field['text'].encode()
        rows = node['lines']
        require(0 < len(identifier) <= 255 and len(text) <= MAX_BYTES and native_text(text),
                'field exceeds the native text profile')
        require(0 <= min(field['caret'], field['anchor']) <= max(field['caret'], field['anchor']) <= len(text),
                'caret outside field')
        require(0 < len(rows) <= MAX_BYTES + 1, 'invalid prepared line count')
        box, paint = node['box'], node['paint']
        result.extend(struct.pack('<7f8I', box['x'], box['y'], box['width'], box['height'],
                                  node['textStyle']['fontSize'], paint['corners']['radius'], paint['border']['width'],
                                  color(paint['background']['color']), color(paint['border']['color']),
                                  color(paint['foreground']), field['caret'], field['anchor'],
                                  len(text), len(rows), len(identifier)))
        result.extend(identifier)
        result.extend(text)
        cursor = 0
        for i, row in enumerate(rows):
            if i and text[cursor:cursor+1] == b'\n':
                cursor += 1
            fragment = row['text'].encode()
            require(text[cursor:cursor+len(fragment)] == fragment, 'line differs from field contents')
            result.extend(struct.pack('<3fII', row['textX'], row['baseline'], row['box']['width'],
                                      cursor, len(fragment)))
            cursor += len(fragment)
        require(cursor == len(text), 'layout omitted field contents')
    return result


def encode_update(before, after):
    # Both projectors retain the same display object while IDs, order, contents
    # and layout context stay the same. A new preparation always travels in full.
    if before['display'] is not after['display']:
        return encode(after)
    fields, focus = after['fields'], after['focus']
    require(len(fields) == len(before['fields']) and 0 <= focus < len(fields), 'invalid retained column')
    changes = bytearray()
    for i, (old, new) in enumerate(zip(before['fields'], fields)):
        if old is new:
            continue
        require(old['id'] == new['id'] and old['text'] == new['text'], 'retained field changed content')
        caret, anchor = new['caret'], new['anchor']
        if old['caret'] != caret or old['anchor'] != anchor:
            require(0 <= min(caret, anchor) <= max(caret, anchor) <= len(new['text']), 'caret outside field')
            changes.extend(struct.pack('<3I', i, caret, anchor))
    return struct.pack('<3I', 0, focus, len(changes) // 12) + changes


def edit(view, query, command):
    parts = command.split()
    require(len(parts) == 5 and parts[0] == b'E', 'invalid edit packet')
    op = parts[1].decode('ascii')
    require(op in OPS, 'unknown edit operation')
    field_index, caret = int(parts[2]), int(parts[3])
    require(0 <= field_index < len(view['fields']) and 0 <= caret <= MAX_BYTES, 'invalid field or position')
    text = bytes.fromhex(parts[4].decode('ascii')) if parts[4] != b'-' else b''
    require(len(text) <= MAX_BYTES and native_text(text), 'invalid edit text')
    if op == 'insert':
        active = view['fields'][view['focus']]
        capacity = MAX_BYTES - len(active['text']) + abs(active['caret'] - active['anchor'])
        text = text[:capacity]
        if not text:
            return view
    target = field_index if op in ('focus', 'extend', 'select-word') else view['focus']
    return query(op, view['fields'][target]['id'], caret, text)


def serve(path, query, refresh=False):
    initial = query()
    encode(initial)  # Validate the app before publishing a socket.
    with socket.socket(socket.AF_UNIX) as listener:
        listener.bind(str(path))
        try:
            listener.listen()
            while True:
                client, _ = listener.accept()
                with client, client.makefile('rb') as incoming:
                    try:
                        hello = incoming.readline(16)
                        if hello not in (b'I\n', b'I2\n'):
                            continue
                        view = query()
                        client.sendall(encode(view))
                        while command := incoming.readline(2 * MAX_BYTES + 100):
                            require(command.endswith(b'\n'), 'incomplete input packet')
                            next_view = query() if refresh and command == b'R\n' else edit(view, query, command)
                            reply = encode_update(view, next_view) if hello == b'I2\n' else encode(next_view)
                            client.sendall(reply)
                            view = next_view
                    except (ValueError, ConnectionError) as exc:
                        print(f'GUI client disconnected: {exc}', file=sys.stderr)
        finally:
            path.unlink(missing_ok=True)


def terminate(signum, frame):
    raise SystemExit(128 + signum)


def main():
    signal.signal(signal.SIGTERM, terminate)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('socket', type=Path)
    parser.add_argument('--width', type=int, default=160)
    parser.add_argument('--wisp', default=os.environ.get('WISP') or shutil.which('wisp'))
    parser.add_argument('--app', nargs=2, default=['goo_app/gui_demo', 'goo_gui_demo'],
                        metavar=('MODULE', 'NAMESPACE'), help='namespace exporting an initial field collection')
    parser.add_argument('--update', help='app update entry with the same signature as goo_gui/dispatch')
    parser.add_argument('--mount', action='append', default=[], help='additional Shrine source mount to load')
    args = parser.parse_args()
    if not args.wisp or not 1 <= args.width <= 100000:
        parser.error('supply WISP or --wisp and a width in 1..100000 CSS pixels')
    with evaluator(args.wisp, args.width, *args.app, args.mount, args.update) as query:
        serve(args.socket, query)


if __name__ == '__main__':
    main()

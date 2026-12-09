#!/usr/bin/env python3
"""Live end-to-end two-Shrine-over-Mesa chat test.

Boots TWO real Shrine worlds (World A and World B) via `x/eden --mount mesa_chat`
on localhost with real Ed25519 keys (`x/mint`) and real Mesa UDP sockets, then
exercises the complete `/mesa-chat` HTTP + JSON API over real Mesa replication:
  1. Static UI assets (/mesa-chat, style.css, app.js) serve 200 OK.
  2. Public profiles published via POST /mesa-chat/api/profile.
  3. World A adds World B (POST /mesa-chat/api/peer/add) and sends a message
     (POST /mesa-chat/api/send) while World B is completely cold.
  4. Real over-the-wire UDP first-contact knock appears in World B's
     GET /mesa-chat/api/state `knocks[]`.
  5. World B accepts the knock (POST /mesa-chat/api/peer/accept-knock) with
     a local nickname -> World A's message & public profile cross encrypted/signed
     Mesa UDP and appear in World B's thread with unread=1.
  6. World B marks read (POST /mesa-chat/api/peer/meta) -> unread=0.
  7. World B sends a threaded reply (POST /mesa-chat/api/send with `reply`) ->
     crosses Mesa UDP back to World A with both messages chronologically ordered
     and World B's public profile visible on World A.
"""
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request

ROOT = Path(__file__).resolve().parents[3]


def free_port(kind=socket.SOCK_STREAM):
    with socket.socket(socket.AF_INET, kind) as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


def http_get(url, timeout=15):
    with urllib.request.urlopen(url, timeout=timeout) as resp:
        return resp.status, resp.read().decode('utf-8')


def http_json(url, payload=None, timeout=20):
    data = None
    headers = {}
    if payload is not None:
        data = json.dumps(payload).encode('utf-8')
        headers['Content-Type'] = 'application/json'
    req = urllib.request.Request(url, data=data, headers=headers)
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return resp.status, json.loads(resp.read().decode('utf-8'))


def wait_until(desc, fn, timeout=120.0, step=0.5):
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline:
        try:
            res = fn()
            if res:
                return res
        except RuntimeError:
            raise
        except Exception as exc:
            last = exc
        time.sleep(step)
    raise AssertionError(f'Timed out waiting for {desc}; last={last}')


def mint_world(ring_path, env):
    out = subprocess.check_output(
        [sys.executable, str(ROOT / 'x/mint'), str(ring_path)],
        cwd=ROOT, env=env, text=True, timeout=300,
    )
    return out.strip().splitlines()[-1]


def start_world(name, node, ring_path, world_dir, http_port, mesa_port, log_path, env):
    cmd = [
        sys.executable, str(ROOT / 'x/eden'),
        '--node', node,
        '--ring', str(ring_path),
        '--world', str(world_dir),
        '--port', str(http_port),
        '--address', f'127.0.0.1:{mesa_port}',
        '--mount', 'mesa_chat',
        '--compiler', 'none',
    ]
    log = log_path.open('w')
    proc = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT)
    return proc, log


def stop_proc(proc):
    if proc is None or proc.poll() is not None:
        return
    proc.terminate()
    try:
        proc.wait(timeout=15)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait(timeout=5)


def main():
    env = dict(os.environ)
    env['_EDEN_NIX_ROOT'] = str(ROOT)
    runtime = env.get('WISP') or shutil.which('wisp')
    if not runtime or not os.access(runtime, os.X_OK):
        raise SystemExit('Run inside `nix develop path:.#eden` or set WISP.')

    work = Path(tempfile.mkdtemp(prefix='mesa-chat-e2e-'))
    procs = []
    logs = []
    try:
        print('[1/6] Minting real Ed25519 Mesa identities for World A and World B...', flush=True)
        ring_a = work / 'ring_a'
        ring_b = work / 'ring_b'
        node_a = mint_world(ring_a, env)
        node_b = mint_world(ring_b, env)
        assert node_a != node_b and node_a.startswith('0x') and node_b.startswith('0x')
        print(f'      World A={node_a}  World B={node_b}', flush=True)

        http_a, http_b = free_port(socket.SOCK_STREAM), free_port(socket.SOCK_STREAM)
        mesa_a, mesa_b = free_port(socket.SOCK_DGRAM), free_port(socket.SOCK_DGRAM)
        url_a = f'http://127.0.0.1:{http_a}/mesa-chat'
        url_b = f'http://127.0.0.1:{http_b}/mesa-chat'

        print(f'[2/6] Booting World A (http={http_a}, udp={mesa_a}) and World B (http={http_b}, udp={mesa_b})...', flush=True)
        pa, la = start_world('A', node_a, ring_a, work / 'world_a', http_a, mesa_a, work / 'a.log', env)
        procs.append(pa); logs.append(la)

        def ready_state(url, proc, label):
            if proc.poll() is not None:
                raise RuntimeError(f'{label} exited early with code {proc.returncode}')
            st, body = http_json(f'{url}/api/state', timeout=10)
            if st == 200 and body.get('self', {}).get('key_hex') and body['self'].get('port', 0) > 0:
                return body
            return None

        sa = wait_until('World A /mesa-chat ready', lambda: ready_state(url_a, pa, 'World A'), timeout=180.0)
        pb, lb = start_world('B', node_b, ring_b, work / 'world_b', http_b, mesa_b, work / 'b.log', env)
        procs.append(pb); logs.append(lb)
        sb = wait_until('World B /mesa-chat ready', lambda: ready_state(url_b, pb, 'World B'), timeout=180.0)
        key_a = sa['self']['key_hex']
        key_b = sb['self']['key_hex']
        assert len(key_a) == 64 and len(key_b) == 64
        print(f'      Both worlds live on Mesa UDP! keyA={key_a[:12]}… keyB={key_b[:12]}…', flush=True)

        # Static assets check
        st_html, html = http_get(url_a)
        st_css, css = http_get(f'{url_a}/style.css')
        st_js, js = http_get(f'{url_a}/app.js')
        assert st_html == 200 and 'Shrine Mesa Chat' in html
        assert st_css == 200 and '--accent' in css
        assert st_js == 200 and '/mesa-chat/api/state' in js
        print('      Static UI assets verified (HTML, CSS, JS = 200 OK).', flush=True)

        print('[3/6] Publishing public profiles and adding World B on World A...', flush=True)
        _, res = http_json(f'{url_a}/api/profile', {'name': 'Alice', 'bio': 'Shrine A online'})
        assert res['ok'] is True
        _, res = http_json(f'{url_b}/api/profile', {'name': 'Bob', 'bio': 'Shrine B online'})
        assert res['ok'] is True

        _, res = http_json(f'{url_a}/api/peer/add', {
            'peer': node_b,
            'key': key_b,
            'host': '127.0.0.1',
            'port': mesa_b,
            'alias': 'Bob (local)',
        })
        assert res['ok'] is True

        print('[4/6] World A sends message -> real UDP first-contact knock arrives on cold World B...', flush=True)
        _, sent1 = http_json(f'{url_a}/api/send', {
            'peer': node_b,
            'body': 'Hello Bob from Alice over real Mesa UDP!',
        })
        assert sent1['ok'] is True
        msg1_id = sent1['id']
        print(f'      Sent msg1 id={msg1_id}', flush=True)

        def b_has_knock():
            _, data = http_json(f'{url_b}/api/state', timeout=10)
            for k in data.get('knocks', []):
                if k['id'] == node_a and k['key_hex'] == key_a:
                    return k
            return None

        knock = wait_until('World B receives real UDP first-contact knock from A', b_has_knock, timeout=60.0)
        print(f'      Knock arrived on cold World B: {knock["id"]} from {knock["host"]}:{knock["port"]}', flush=True)

        print('[5/6] World B accepts knock -> Alice message & public profile cross Mesa UDP...', flush=True)
        _, acc = http_json(f'{url_b}/api/peer/accept-knock', {'peer': node_a, 'alias': 'Alice'})
        assert acc['ok'] is True

        def b_got_msg_and_profile():
            _, data = http_json(f'{url_b}/api/state', timeout=10)
            msgs = data.get('messages', {}).get(node_a, [])
            peer = next((p for p in data.get('peers', []) if p['id'] == node_a), None)
            if msgs and any(m['body'] == 'Hello Bob from Alice over real Mesa UDP!' for m in msgs):
                if peer and peer.get('remote_name') == 'Alice':
                    return (peer, msgs)
            return None

        peer_a_on_b, msgs_on_b = wait_until('World B receives msg1 + Alice profile', b_got_msg_and_profile, timeout=60.0)
        assert peer_a_on_b['unread'] == 1, f'Expected unread=1, got {peer_a_on_b}'
        assert peer_a_on_b['remote_bio'] == 'Shrine A online'
        print(f'      Message & profile landed on World B! unread={peer_a_on_b["unread"]} remote_name={peer_a_on_b["remote_name"]}', flush=True)

        # Mark read on World B
        last_ts = msgs_on_b[-1]['ts']
        _, mr = http_json(f'{url_b}/api/peer/meta', {'peer': node_a, 'last_read': last_ts})
        assert mr['ok'] is True
        _, sb2 = http_json(f'{url_b}/api/state')
        peer_a_after = next(p for p in sb2['peers'] if p['id'] == node_a)
        assert peer_a_after['unread'] == 0, f'Expected unread=0 after mark_read, got {peer_a_after}'

        print('[6/6] World B replies with threaded reply -> crosses back to World A...', flush=True)
        _, sent2 = http_json(f'{url_b}/api/send', {
            'peer': node_a,
            'body': 'Hey Alice! Loud and clear over Mesa.',
            'reply': msg1_id,
        })
        assert sent2['ok'] is True

        def a_got_reply_and_profile():
            _, data = http_json(f'{url_a}/api/state', timeout=10)
            msgs = data.get('messages', {}).get(node_b, [])
            peer = next((p for p in data.get('peers', []) if p['id'] == node_b), None)
            if len(msgs) >= 2 and msgs[-1]['body'] == 'Hey Alice! Loud and clear over Mesa.':
                if peer and peer.get('remote_name') == 'Bob':
                    return (peer, msgs)
            return None

        peer_b_on_a, msgs_on_a = wait_until('World A receives reply + Bob profile', a_got_reply_and_profile, timeout=60.0)
        assert msgs_on_a[0]['mine'] is True
        assert msgs_on_a[1]['mine'] is False
        assert msgs_on_a[1]['reply'] == msg1_id
        assert peer_b_on_a['remote_bio'] == 'Shrine B online'
        print(f'      Threaded reply & Bob profile landed on World A! thread_len={len(msgs_on_a)} reply={msgs_on_a[1]["reply"]}', flush=True)
        print('MESA-CHAT-E2E-PASS', flush=True)
        return 0
    except Exception:
        for rel in ('a.log', 'world_a/out.log', 'b.log', 'world_b/out.log'):
            p = work / rel
            if p.exists():
                print(f'=== {rel} (tail) ===\n{p.read_text(errors="replace")[-2500:]}', file=sys.stderr, flush=True)
        raise
    finally:
        for p in procs:
            stop_proc(p)
        for l in logs:
            try:
                l.close()
            except OSError:
                pass
        shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    raise SystemExit(main())

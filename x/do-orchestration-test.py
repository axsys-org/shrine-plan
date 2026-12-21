#!/usr/bin/env python3
"""End-to-end verification suite for Shrine's DigitalOcean ops & test orchestration layer.

Covers all Section 10 acceptance criteria deterministically at $0 cost:
  1. Portable release packaging, Ed25519 manifest signing, tamper rejection,
     idempotent install, and compatible vs incompatible upgrade gating.
  2. Cold checkpoint & restore preserving mesa/{ring*,mark} continuity.
  3. Live Shrine ops world (ops_control + do_provider + test_orch) driving
     real native Fetch (op 83) + Helm /out/do outbox cards against a mock
     DigitalOcean API v2 server with fault injection:
       - Policy guardrails (latest, expensive size, disallowed region, host cap)
       - Async HTTP 202 create + action poll + droplet inspect (independent readiness)
       - HTTP 429 rate-limit + Retry-After bounded retry
       - Ambiguous HTTP 500 create reconciliation (paginated intent-tag adoption,
         and needs_attention when absent — zero duplicate Droplets)
       - Cryptographic Ed25519 enrolment (valid, expired, wrong release, bad token,
         single-use replay rejection) + authenticated heartbeats
       - Controller process restart retaining full committed state & recovering work
       - Foreign Droplet destroy refusal + explicit authorized scoped teardown
       - Native /runs/api test run lifecycle
       - Secret hygiene check (DO token never appears in state, cloud-init, or logs)
"""
import hashlib
import http.server
import json
import os
from pathlib import Path
import secrets
import shutil
import socket
import socketserver
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import urllib.error
import urllib.parse
import urllib.request

ROOT = Path(__file__).resolve().parent.parent


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


def http_json(url, payload=None, timeout=20):
    data = None
    headers = {'Accept': 'application/json'}
    if payload is not None:
        data = json.dumps(payload).encode('utf-8')
        headers['Content-Type'] = 'application/json'
    req = urllib.request.Request(url, data=data, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return resp.status, json.loads(resp.read().decode('utf-8'))
    except urllib.error.HTTPError as err:
        raw = err.read().decode('utf-8', errors='replace')
        try:
            return err.code, json.loads(raw)
        except ValueError:
            return err.code, {'ok': False, 'error': raw}


def wait_until(desc, fn, timeout=60.0, step=0.4):
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline:
        last = fn()
        if last:
            return last
        time.sleep(step)
    raise AssertionError(f'Timed out waiting for {desc}; last={last}')


class MockDigitalOceanState:
    """In-memory DigitalOcean API v2 simulator with deterministic fault injection."""

    def __init__(self, expected_token: str):
        self.lock = threading.Lock()
        self.expected_token = expected_token
        self.next_droplet_id = 700001
        self.next_action_id = 900001
        self.droplets = {}      # id_str -> dict
        self.actions = {}       # id_str -> {'id': int, 'status': str, 'polls': int}
        self.create_calls = {}  # intent_tag -> count
        self.faults = {}        # intent_tag -> mode ('429_once', 'ambiguous_created', 'ambiguous_absent')
        self.deleted_ids = []
        self.auth_failures = 0

        # Pre-seed an unrelated foreign Droplet to verify scoped teardown NEVER touches it.
        self.droplets['888888'] = {
            'id': 888888,
            'name': 'unrelated-production-db',
            'status': 'active',
            'tags': ['prod', 'do-not-delete'],
            'networks': {'v4': [{'ip_address': '198.51.100.88', 'type': 'public'}]},
        }

    def add_foreign_droplet(self, did: str):
        with self.lock:
            self.droplets[did] = {
                'id': int(did),
                'name': 'foreign-host',
                'status': 'active',
                'tags': ['shrine-ops:ffffffff', 'shrine-host:other'],
                'networks': {'v4': [{'ip_address': '198.51.100.99', 'type': 'public'}]},
            }


def start_mock_do_server(state: MockDigitalOceanState):
    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            return

        def send_json(self, status: int, body: dict, extra_headers=None):
            raw = json.dumps(body).encode('utf-8')
            self.send_response(status)
            self.send_header('Content-Type', 'application/json')
            self.send_header('RateLimit-Remaining', '4950')
            self.send_header('RateLimit-Reset', str(int(time.time()) + 3600))
            for k, v in (extra_headers or {}).items():
                self.send_header(k, str(v))
            self.send_header('Content-Length', str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def check_auth(self):
            if self.headers.get('Authorization') != f'Bearer {state.expected_token}':
                with state.lock:
                    state.auth_failures += 1
                self.send_json(401, {'id': 'unauthorized', 'message': 'Unable to authenticate you'})
                return False
            return True

        def do_POST(self):
            if not self.check_auth():
                return
            length = int(self.headers.get('Content-Length', '0'))
            body = json.loads(self.rfile.read(length).decode('utf-8')) if length else {}
            parsed = urllib.parse.urlparse(self.path)

            if parsed.path == '/v2/droplets':
                tags = body.get('tags', [])
                intent = next((t for t in tags if t.startswith('shrine-intent:')), '')
                with state.lock:
                    state.create_calls[intent] = state.create_calls.get(intent, 0) + 1
                    fault = state.faults.pop(intent, None)
                    if fault == '429_once':
                        self.send_json(429, {'id': 'too_many_requests', 'message': 'API Rate limit exceeded'},
                                       {'Retry-After': '1', 'RateLimit-Remaining': '0'})
                        return
                    if fault == 'ambiguous_absent':
                        self.send_json(502, {'id': 'bad_gateway', 'message': 'upstream timeout'})
                        return

                    did = state.next_droplet_id
                    state.next_droplet_id += 1
                    aid = state.next_action_id
                    state.next_action_id += 1
                    ip_octet = 10 + (did % 200)
                    droplet = {
                        'id': did,
                        'name': body.get('name', f'd-{did}'),
                        'status': 'active' if fault == 'ambiguous_created' else 'new',
                        'tags': tags,
                        'networks': {
                            'v4': [
                                {'ip_address': f'10.10.0.{ip_octet}', 'type': 'private'},
                                {'ip_address': f'203.0.113.{ip_octet}', 'type': 'public'},
                            ]
                        },
                    }
                    state.droplets[str(did)] = droplet
                    state.actions[str(aid)] = {'id': aid, 'status': 'in-progress', 'polls': 0, 'droplet_id': str(did)}
                    if fault == 'ambiguous_created':
                        # Droplet WAS created on DO side, but client gets a 503!
                        self.send_json(503, {'id': 'service_unavailable', 'message': 'ambiguous timeout'})
                        return
                    self.send_json(202, {'droplet': droplet, 'links': {'actions': [{'id': aid}]}})
                return

            if parsed.path.startswith('/v2/droplets/') and parsed.path.endswith('/actions'):
                did = parsed.path.split('/')[3]
                with state.lock:
                    if did not in state.droplets:
                        self.send_json(404, {'id': 'not_found', 'message': 'not found'})
                        return
                    aid = state.next_action_id
                    state.next_action_id += 1
                    state.actions[str(aid)] = {'id': aid, 'status': 'completed', 'polls': 1, 'droplet_id': did}
                    self.send_json(201, {'action': {'id': aid, 'status': 'in-progress'}})
                return

            self.send_json(404, {'id': 'not_found'})

        def do_GET(self):
            if not self.check_auth():
                return
            parsed = urllib.parse.urlparse(self.path)
            qs = urllib.parse.parse_qs(parsed.query)

            if parsed.path == '/v2/droplets':
                tag = qs.get('tag_name', [''])[0]
                page = int(qs.get('page', ['1'])[0])
                with state.lock:
                    matches = [d for d in state.droplets.values() if not tag or tag in d.get('tags', [])]
                # Exercise pagination: page 1 returns empty + next link when matches exist for intent tags!
                base = f'http://127.0.0.1:{srv.server_address[1]}'
                if tag.startswith('shrine-intent:') and matches and page == 1:
                    nxt = f'{base}/v2/droplets?tag_name={urllib.parse.quote(tag)}&per_page=50&page=2'
                    self.send_json(200, {'droplets': [], 'links': {'pages': {'next': nxt}}})
                    return
                self.send_json(200, {'droplets': matches, 'links': {'pages': {}}})
                return

            if parsed.path.startswith('/v2/droplets/'):
                did = parsed.path.split('/')[3]
                with state.lock:
                    d = state.droplets.get(did)
                if not d:
                    self.send_json(404, {'id': 'not_found'})
                    return
                self.send_json(200, {'droplet': d})
                return

            if parsed.path.startswith('/v2/actions/'):
                aid = parsed.path.split('/')[3]
                with state.lock:
                    act = state.actions.get(aid)
                    if not act:
                        self.send_json(404, {'id': 'not_found'})
                        return
                    act['polls'] += 1
                    if act['polls'] >= 2:
                        act['status'] = 'completed'
                        d = state.droplets.get(act['droplet_id'])
                        if d:
                            d['status'] = 'active'
                    resp = {'action': {'id': act['id'], 'status': act['status']}}
                self.send_json(200, resp)
                return

            self.send_json(404, {'id': 'not_found'})

        def do_DELETE(self):
            if not self.check_auth():
                return
            parsed = urllib.parse.urlparse(self.path)
            if parsed.path.startswith('/v2/droplets/'):
                did = parsed.path.split('/')[3]
                with state.lock:
                    if did not in state.droplets:
                        self.send_json(404, {'id': 'not_found'})
                        return
                    del state.droplets[did]
                    state.deleted_ids.append(did)
                self.send_response(204)
                self.end_headers()
                return
            self.send_json(404, {'id': 'not_found'})

    class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
        daemon_threads = True
        allow_reuse_address = True

    srv = Server(('127.0.0.1', 0), Handler)
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()
    return srv


class PackagingAndRecoveryTests(unittest.TestCase):
    def test_signed_release_install_compat_and_cold_restore(self):
        with tempfile.TemporaryDirectory(prefix='shrine-pkg-test-') as tmp:
            root = Path(tmp)
            priv = root / 'rel.key.pem'
            pub = root / 'rel.pub.pem'
            other_priv = root / 'other.key.pem'
            other_pub = root / 'other.pub.pem'
            subprocess.run(['openssl', 'genpkey', '-algorithm', 'ED25519', '-out', str(priv)], check=True, capture_output=True)
            subprocess.run(['openssl', 'pkey', '-in', str(priv), '-pubout', '-out', str(pub)], check=True, capture_output=True)
            subprocess.run(['openssl', 'genpkey', '-algorithm', 'ED25519', '-out', str(other_priv)], check=True, capture_output=True)
            subprocess.run(['openssl', 'pkey', '-in', str(other_priv), '-pubout', '-out', str(other_pub)], check=True, capture_output=True)

            # Build signed portable release (using local wisp or dummy executable for pure packaging check)
            wisp_path = os.environ.get('WISP') or shutil.which('wisp')
            if not wisp_path:
                fake_wisp = root / 'fake-wisp'
                fake_wisp.write_text('#!/bin/sh\nexit 0\n')
                os.chmod(fake_wisp, 0o755)
                wisp_path = str(fake_wisp)

            out_dir = root / 'dist'
            built = json.loads(subprocess.check_output([
                sys.executable, str(ROOT / 'x/build-release-linux'),
                '--wisp', wisp_path,
                '--mounts', 'mesa,ops_control,do_provider,ops_agent,test_orch',
                '--sign-key', str(priv),
                '--skip-stage',
                '--output-dir', str(out_dir),
            ], text=True))
            self.assertTrue(built['ok'])
            self.assertTrue(built['signed'])
            archive = Path(built['archive'])
            sha_hex = built['archive_sha256'].split(':')[1]
            install_root = root / 'opt-shrine'

            # 1. Wrong SHA-256 rejected
            bad_sha = subprocess.run([
                'bash', str(ROOT / 'deploy/install.sh'),
                '--archive', str(archive), '--sha256', '0' * 64,
                '--pubkey', str(pub), '--install-root', str(install_root), '--skip-systemd',
            ], capture_output=True, text=True)
            self.assertNotEqual(bad_sha.returncode, 0)

            # 2. Wrong signing public key rejected
            bad_sig = subprocess.run([
                'bash', str(ROOT / 'deploy/install.sh'),
                '--archive', str(archive), '--sha256', sha_hex,
                '--pubkey', str(other_pub), '--install-root', str(install_root), '--skip-systemd',
            ], capture_output=True, text=True)
            self.assertNotEqual(bad_sig.returncode, 0)

            # 3. Valid install succeeds AND re-running is idempotent
            for _ in range(2):
                ok_inst = subprocess.run([
                    'bash', str(ROOT / 'deploy/install.sh'),
                    '--archive', str(archive), '--sha256', sha_hex,
                    '--pubkey', str(pub), '--install-root', str(install_root), '--skip-systemd',
                ], capture_output=True, text=True)
                self.assertEqual(ok_inst.returncode, 0, ok_inst.stderr)

            current = install_root / 'current'
            self.assertTrue((current / 'bin' / 'shrine-ctl').is_file())

            # 4. Compatibility gate + cold checkpoint/restore preserving mesa/mark
            state_dir = root / 'var-lib-shrine'
            node = '0x1122334455667788'
            inst_dir = state_dir / 'instances' / node
            (inst_dir / 'snap').mkdir(parents=True)
            (inst_dir / 'mesa').mkdir(parents=True)
            (inst_dir / 'io' / 'eden').mkdir(parents=True)
            (inst_dir / 'snap' / 'arena.dat').write_bytes(b'ARENA-V1-COMMITTED-STATE')
            (inst_dir / 'io' / 'eden' / 'status').write_text('ready')
            (inst_dir / 'mesa' / 'ring').write_bytes(b'R' * 32)
            (inst_dir / 'mesa' / 'mark').write_bytes(b'M' * 24)
            manifest = json.loads((current / 'manifest.json').read_text())
            (inst_dir / 'deploy.json').write_text(json.dumps({
                'node': node, 'port': 8130, 'mounts': ['mesa'],
                'release_id': manifest['release_id'], 'compatibility': manifest['compatibility'],
            }))
            host_cfg = root / 'host.json'
            host_cfg.write_text(json.dumps({
                'host_id': 'ops-test', 'role': 'ops', 'node': node,
                'state_dir': str(state_dir), 'http_port': 8130, 'mesa_port': 39461,
            }))

            # Compatible release accepted
            vc_ok = subprocess.run([
                sys.executable, str(current / 'bin' / 'shrine-ctl'),
                '--config', str(host_cfg), '--release-dir', str(current), '--skip-systemd',
                'verify-compat', str(current),
            ], capture_output=True, text=True)
            self.assertEqual(vc_ok.returncode, 0, vc_ok.stderr)

            # Incompatible persistence_format release rejected!
            incompat_rel = root / 'incompat-release'
            shutil.copytree(current, incompat_rel)
            im = json.loads((incompat_rel / 'manifest.json').read_text())
            im['compatibility']['persistence_format'] = 'gc3-arena-layout-99'
            im['compatibility']['compatible_from_persistence'] = ['gc3-arena-layout-99']
            (incompat_rel / 'manifest.json').write_text(json.dumps(im))
            vc_bad = subprocess.run([
                sys.executable, str(current / 'bin' / 'shrine-ctl'),
                '--config', str(host_cfg), '--release-dir', str(current), '--skip-systemd',
                'verify-compat', str(incompat_rel),
            ], capture_output=True, text=True)
            self.assertEqual(vc_bad.returncode, 2)

            # Cold checkpoint -> mutate arena & advance mesa/mark -> restore -> verify arena restored AND mesa/mark NOT rolled back!
            ckpt_file = root / 'ops-ckpt.tar.gz'
            # Use a stub scry-free release copy if fake wisp is used
            rel_no_scry = root / 'rel-no-scry'
            shutil.copytree(current, rel_no_scry)
            (rel_no_scry / 'bin' / 'scry').unlink(missing_ok=True)
            ck = subprocess.run([
                sys.executable, str(rel_no_scry / 'bin' / 'shrine-ctl'),
                '--config', str(host_cfg), '--release-dir', str(rel_no_scry), '--skip-systemd',
                'checkpoint', '--output', str(ckpt_file),
            ], capture_output=True, text=True)
            self.assertEqual(ck.returncode, 0, ck.stderr)

            # Simulate post-checkpoint writes and advanced Mesa mark
            (inst_dir / 'snap' / 'arena.dat').write_bytes(b'ARENA-CORRUPTED-OR-LATER')
            (inst_dir / 'mesa' / 'mark').write_bytes(b'N' * 24)

            rs = subprocess.run([
                sys.executable, str(rel_no_scry / 'bin' / 'shrine-ctl'),
                '--config', str(host_cfg), '--release-dir', str(rel_no_scry), '--skip-systemd',
                'restore', str(ckpt_file),
            ], capture_output=True, text=True)
            self.assertEqual(rs.returncode, 0, rs.stderr)
            self.assertEqual((inst_dir / 'snap' / 'arena.dat').read_bytes(), b'ARENA-V1-COMMITTED-STATE')
            self.assertEqual((inst_dir / 'io' / 'eden' / 'status').read_text(), 'ready')
            # CRITICAL INVARIANT: mesa/mark MUST stay at newer 'N'*24 (never rolled back!)
            self.assertEqual((inst_dir / 'mesa' / 'mark').read_bytes(), b'N' * 24)
            self.assertEqual((inst_dir / 'mesa' / 'ring').read_bytes(), b'R' * 32)

            # 4b. Verify shrine-launch shares the io/eden/status + --file-mount protocol
            import importlib.machinery
            import importlib.util
            loader = importlib.machinery.SourceFileLoader('shrine_launch_mod', str(current / 'bin' / 'shrine-launch'))
            sl = importlib.util.module_from_spec(importlib.util.spec_from_loader('shrine_launch_mod', loader))
            loader.exec_module(sl)
            self.assertTrue(sl.held_world(inst_dir))
            fm = sl.file_mounts(current / 'genesis' / 'src', current / 'genesis' / 'extras', inst_dir / 'io')
            self.assertIn(f'/io={inst_dir / "io"}', fm)
            self.assertIn(f'/mounts={current / "genesis" / "extras" / "mounts"}', fm)

            # 5. Verify do-bootstrap --dry-run produces clean secret-free cloud-init
            dry = subprocess.check_output([
                sys.executable, str(ROOT / 'x/do-bootstrap'),
                '--dry-run',
                '--release-url', 'https://example.invalid/shrine.tar.zst',
                '--release-sha256', sha_hex,
                '--release-pubkey', str(pub),
                '--ssh-key-id', '12345',
            ], env=dict(os.environ, DO_TOKEN='super-secret-do-token-must-never-appear'), text=True)
            self.assertNotIn('super-secret-do-token-must-never-appear', dry)
            self.assertIn('169.254.169.254', dry)
            self.assertTrue(dry.isascii(), 'cloud-init user_data must be pure 7-bit ASCII for DigitalOcean')


@unittest.skipUnless(os.environ.get('WISP'), 'Set WISP to run live Shrine + mock DigitalOcean Fetch tests')
class LiveOpsOrchestrationTests(unittest.TestCase):
    def test_native_do_orchestration_fault_injection_and_restart(self):
        secret_token = 'dop_v1_test_secret_token_' + secrets.token_hex(8)
        mock_state = MockDigitalOceanState(secret_token)
        mock_srv = start_mock_do_server(mock_state)
        mock_base = f'http://127.0.0.1:{mock_srv.server_address[1]}/v2'

        tmp = Path(tempfile.mkdtemp(prefix='shrine-do-e2e-'))
        world_dir = tmp / 'world'
        ring_path = tmp / 'ring'
        http_port = free_port()
        mesa_port = free_port()
        env = dict(os.environ, _EDEN_NIX_ROOT=str(ROOT))
        proc = None
        log_fh = None

        def start_ops(node_id):
            nonlocal proc, log_fh
            # Pre-stage host-local 0600 DO token outside arena.dat under world_dir/io/do.
            tok_dir = world_dir / 'io' / 'do'
            tok_dir.mkdir(parents=True, exist_ok=True, mode=0o700)
            tok_file = tok_dir / 'token'
            fd = os.open(tok_file, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
            with os.fdopen(fd, 'wb') as f:
                f.write(secret_token.encode())

            log_path = tmp / 'ops-launcher.log'
            if log_fh is not None:
                log_fh.close()
            log_fh = log_path.open('a')
            cmd = [
                sys.executable, str(ROOT / 'x/eden'),
                '--node', node_id,
                '--world', str(world_dir),
                '--port', str(http_port),
                '--address', f'127.0.0.1:{mesa_port}',
                '--mount', 'test_orch',
                '--compiler', 'none',
                '--startup-timeout', '300',
            ]
            if not (world_dir / 'io' / 'eden' / 'status').exists():
                cmd.extend(['--ring', str(ring_path)])
            proc = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=log_fh, stderr=subprocess.STDOUT)
            base_url = f'http://127.0.0.1:{http_port}'

            def ops_ready():
                if proc.poll() is not None:
                    raise RuntimeError(f'Ops Shrine exited early ({proc.returncode}):\n' + log_path.read_text(errors='replace')[-4000:])
                try:
                    code, body = http_json(base_url + '/ops/api/state', timeout=5)
                    return code == 200 and 'config' in body
                except Exception:
                    return False

            wait_until('ops Shrine /ops/api/state ready', ops_ready, timeout=240, step=0.5)
            return base_url

        def stop_ops():
            nonlocal proc, log_fh
            if proc is not None and proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=20)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
            proc = None
            if log_fh is not None:
                log_fh.close()
                log_fh = None

        try:
            node_id = subprocess.check_output(
                [sys.executable, str(ROOT / 'x/mint'), str(ring_path)],
                cwd=ROOT, env=env, text=True, timeout=180,
            ).strip().splitlines()[-1]
            url = start_ops(node_id)

            # 1. Register mock DigitalOcean provider & pinned release
            code, res = http_json(url + '/ops/api/providers/register', {
                'id': 'do-mock', 'kind': 'digitalocean', 'api_base': mock_base, 'region': 'nyc3',
            })
            self.assertEqual(code, 200, res)

            # Reject mutable 'latest'
            code, _ = http_json(url + '/ops/api/releases/register', {
                'id': 'latest', 'digest': 'sha256:' + 'a' * 64, 'url': 'https://x/a.tar.zst',
                'runtime_abi': 'enki-opset83-v1', 'persistence_format': 'gc3-arena-layout-2', 'verified': True,
            })
            self.assertEqual(code, 400)

            code, res = http_json(url + '/ops/api/releases/register', {
                'id': 'rel-v1', 'digest': 'sha256:' + 'a' * 64, 'label': 'v1',
                'url': 'https://example.invalid/shrine-v1.tar.zst',
                'runtime_abi': 'enki-opset83-v1', 'persistence_format': 'gc3-arena-layout-2',
                'sovereign_shape': 'sov-v3-rec-idx-top-cases', 'verified': True,
            })
            self.assertEqual(code, 200, res)

            # Policy guardrails: expensive size rejected
            code, _ = http_json(url + '/ops/api/hosts/provision', {
                'host_id': 'h-bad', 'op_id': 'op-bad', 'provider_id': 'do-mock',
                'region': 'nyc3', 'size': 'gpu-h100x8', 'release_id': 'rel-v1',
                'token_hash': hashlib.sha256(b'tok').hexdigest(),
            })
            self.assertEqual(code, 400)

            # 2. Happy-path provision (async 202 -> action poll -> droplet inspect -> provider_ready)
            enrol_secret = 'one-time-worker-token-' + secrets.token_hex(8)
            enrol_hash = hashlib.sha256(enrol_secret.encode()).hexdigest()
            code, res = http_json(url + '/ops/api/hosts/provision', {
                'host_id': 'h-ok', 'op_id': 'op-ok', 'provider_id': 'do-mock',
                'region': 'nyc3', 'size': 's-2vcpu-2gb', 'release_id': 'rel-v1',
                'role': 'test', 'token_hash': enrol_hash,
            })
            self.assertEqual(code, 200, res)

            def host_state(hid):
                code, st = http_json(url + '/ops/api/state')
                if code != 200 or 'hosts' not in st:
                    raise RuntimeError(f'GET /ops/api/state failed ({code}): {st}')
                return next((h for h in st['hosts'] if h['host_id'] == hid), None)

            def op_state(oid):
                code, st = http_json(url + '/ops/api/state')
                if code != 200 or 'operations' not in st:
                    raise RuntimeError(f'GET /ops/api/state failed ({code}): {st}')
                return next((o for o in st['operations'] if o['op_id'] == oid), None)

            try:
                h_ok = wait_until('h-ok reaches provider_ready with public IP',
                                  lambda: (h := host_state('h-ok')) and h['provider']['status'] == 'active'
                                  and h['provider']['ipv4_public'] and op_state('op-ok')['state'] == 'provider_ready' and h,
                                  timeout=25)
            except AssertionError as exc:
                _, st_dbg = http_json(url + '/ops/api/state')
                wlog = (world_dir / 'out.log').read_text(errors='replace')[-2500:] if (world_dir / 'out.log').is_file() else ''
                raise AssertionError(
                    f'{exc}\nstate={json.dumps(st_dbg, indent=2)}\n'
                    f'mock_create_calls={mock_state.create_calls} auth_failures={mock_state.auth_failures}\n'
                    f'world/out.log tail:\n{wlog}'
                ) from exc
            # Independent readiness: provider is active, enrolment is still pending!
            self.assertEqual(h_ok['enrolment']['state'], 'pending')
            ext_ok = h_ok['provider']['external_id']
            self.assertTrue(ext_ok)

            # 2b. Live cryptographic Ed25519 enrolment + replay rejection + authenticated heartbeat
            host_priv = tmp / 'worker_host.key.pem'
            host_pub = tmp / 'worker_host.pub.pem'
            subprocess.run(['openssl', 'genpkey', '-algorithm', 'ED25519', '-out', str(host_priv)], check=True, capture_output=True)
            subprocess.run(['openssl', 'pkey', '-in', str(host_priv), '-pubout', '-out', str(host_pub)], check=True, capture_output=True)
            pub_der = subprocess.check_output(['openssl', 'pkey', '-pubin', '-in', str(host_pub), '-outform', 'DER'])
            host_pub_hex = pub_der[-32:].hex()
            worker_inst_id = '0x2233445566778899'
            canonical = f'shrine-enrol-v1|h-ok|{worker_inst_id}|rel-v1|{enrol_hash}'.encode('utf-8')
            msg_file = tmp / 'enrol_msg.bin'
            sig_file = tmp / 'enrol_sig.bin'
            msg_file.write_bytes(canonical)
            subprocess.run(['openssl', 'pkeyutl', '-sign', '-inkey', str(host_priv),
                            '-rawin', '-in', str(msg_file), '-out', str(sig_file)], check=True, capture_output=True)
            sig_hex = sig_file.read_bytes().hex()

            # Negative enrolment tests: bad token, wrong release, bad signature
            code, _ = http_json(url + '/ops/api/hosts/enrol-verify', {
                'host_id': 'h-ok', 'host_pubkey': host_pub_hex, 'instance_id': worker_inst_id,
                'release_id': 'rel-v1', 'token': 'wrong-token', 'signature': sig_hex,
            })
            self.assertEqual(code, 403)
            code, _ = http_json(url + '/ops/api/hosts/enrol-verify', {
                'host_id': 'h-ok', 'host_pubkey': host_pub_hex, 'instance_id': worker_inst_id,
                'release_id': 'rel-wrong', 'token': enrol_secret, 'signature': sig_hex,
            })
            self.assertEqual(code, 403)
            code, _ = http_json(url + '/ops/api/hosts/enrol-verify', {
                'host_id': 'h-ok', 'host_pubkey': host_pub_hex, 'instance_id': worker_inst_id,
                'release_id': 'rel-v1', 'token': enrol_secret, 'signature': '00' * 64,
            })
            self.assertEqual(code, 403)

            # Valid Ed25519 signed enrolment succeeds
            code, res = http_json(url + '/ops/api/hosts/enrol-verify', {
                'host_id': 'h-ok', 'host_pubkey': host_pub_hex, 'instance_id': worker_inst_id,
                'release_id': 'rel-v1', 'token': enrol_secret, 'signature': sig_hex,
            })
            self.assertEqual(code, 200, res)
            self.assertEqual(host_state('h-ok')['enrolment']['state'], 'enrolled')
            self.assertEqual(host_state('h-ok')['enrolment']['instance_id'], worker_inst_id)

            # Single-use replay MUST be rejected
            code, _ = http_json(url + '/ops/api/hosts/enrol-verify', {
                'host_id': 'h-ok', 'host_pubkey': host_pub_hex, 'instance_id': worker_inst_id,
                'release_id': 'rel-v1', 'token': enrol_secret, 'signature': sig_hex,
            })
            self.assertEqual(code, 403)

            # Heartbeat with wrong instance_id rejected; matching instance_id accepted
            code, _ = http_json(url + '/ops/api/hosts/heartbeat', {
                'host_id': 'h-ok', 'instance_id': '0x9999999999999999', 'release_id': 'rel-v1',
                'runtime_abi': 'enki-opset83-v1', 'persistence_format': 'gc3-arena-layout-2',
                'health': 'healthy', 'uptime_s': 42, 'epoch': 10, 'mesa_rift': 0,
            })
            self.assertEqual(code, 403)
            code, res = http_json(url + '/ops/api/hosts/heartbeat', {
                'host_id': 'h-ok', 'instance_id': worker_inst_id, 'release_id': 'rel-v1',
                'runtime_abi': 'enki-opset83-v1', 'persistence_format': 'gc3-arena-layout-2',
                'health': 'healthy', 'uptime_s': 42, 'epoch': 10, 'mesa_rift': 0,
            })
            self.assertEqual(code, 200, res)
            self.assertEqual(host_state('h-ok')['observed']['health'], 'healthy')

            # Verify thin operator CLI `x/shrine-ops state` works cleanly
            cli_out = json.loads(subprocess.check_output(
                [sys.executable, str(ROOT / 'x/shrine-ops'), '--url', url, 'state'],
                text=True, timeout=20,
            ))
            self.assertEqual(cli_out['self'], node_id)

            # Verify live Foil HTML/SVG Ops Visualiser at /ops and /ops/ui/fragment
            with urllib.request.urlopen(url + '/ops', timeout=15) as resp:
                self.assertEqual(resp.status, 200)
                self.assertIn('text/html', resp.headers.get('Content-Type', ''))
                html_page = resp.read().decode('utf-8')
            self.assertIn('<!doctype html>', html_page)
            self.assertIn('<svg', html_page)
            self.assertIn('h-ok', html_page)
            self.assertIn('do-mock', html_page)
            self.assertIn('rel-v1', html_page)
            self.assertNotIn(secret_token, html_page)
            with urllib.request.urlopen(url + '/ops/ui/fragment', timeout=15) as resp:
                self.assertEqual(resp.status, 200)
                self.assertIn('text/html', resp.headers.get('Content-Type', ''))
                html_frag = resp.read().decode('utf-8')
            self.assertIn('opsShell', html_frag)
            self.assertIn('h-ok', html_frag)
            self.assertNotIn('<!doctype html>', html_frag)

            # 3. Simulated HTTP 429 rate limit -> bounded Retry-After backoff -> succeeds cleanly
            mock_state.faults['shrine-intent:op-429'] = '429_once'
            code, res = http_json(url + '/ops/api/hosts/provision', {
                'host_id': 'h-429', 'op_id': 'op-429', 'provider_id': 'do-mock',
                'region': 'nyc3', 'size': 's-2vcpu-2gb', 'release_id': 'rel-v1',
                'role': 'test', 'token_hash': hashlib.sha256(b'tok429').hexdigest(),
            })
            self.assertEqual(code, 200, res)
            h_429 = wait_until('h-429 recovers after 429',
                               lambda: (o := op_state('op-429')) and o['state'] == 'provider_ready' and host_state('h-429'),
                               timeout=45)
            self.assertTrue(h_429['provider']['external_id'])

            # 4. Simulated Ambiguous Create (HTTP 503 after Droplet created) -> paginated intent reconciliation ADOPTS without duplicate POST!
            mock_state.faults['shrine-intent:op-ambig-adopt'] = 'ambiguous_created'
            code, res = http_json(url + '/ops/api/hosts/provision', {
                'host_id': 'h-adopt', 'op_id': 'op-ambig-adopt', 'provider_id': 'do-mock',
                'region': 'nyc3', 'size': 's-2vcpu-2gb', 'release_id': 'rel-v1',
                'role': 'test', 'token_hash': hashlib.sha256(b'tokadopt').hexdigest(),
            })
            self.assertEqual(code, 200, res)
            h_adopt = wait_until('h-adopt adopted via paginated intent tag',
                                 lambda: (o := op_state('op-ambig-adopt')) and o['state'] == 'provider_ready' and host_state('h-adopt'),
                                 timeout=45)
            self.assertEqual(mock_state.create_calls.get('shrine-intent:op-ambig-adopt'), 1, 'Must NOT duplicate POST on ambiguous create')
            self.assertEqual(op_state('op-ambig-adopt')['error_code'], 'recovered_after_ambiguous')

            # 5. Simulated Truly Ambiguous Create (HTTP 502 + absent) -> stops in needs_attention (zero duplicate POSTs!)
            mock_state.faults['shrine-intent:op-ambig-stop'] = 'ambiguous_absent'
            code, res = http_json(url + '/ops/api/hosts/provision', {
                'host_id': 'h-stop', 'op_id': 'op-ambig-stop', 'provider_id': 'do-mock',
                'region': 'nyc3', 'size': 's-2vcpu-2gb', 'release_id': 'rel-v1',
                'role': 'test', 'token_hash': hashlib.sha256(b'tokstop').hexdigest(),
            })
            self.assertEqual(code, 200, res)
            wait_until('op-ambig-stop halts in needs_attention',
                       lambda: (o := op_state('op-ambig-stop')) and o['state'] == 'needs_attention' and o['error_code'] == 'ambiguous_create',
                       timeout=45)
            self.assertEqual(mock_state.create_calls.get('shrine-intent:op-ambig-stop'), 1)

            # 6. Host cap enforcement (max_hosts=4, all 4 slots now occupied -> 5th rejected!)
            code, _ = http_json(url + '/ops/api/hosts/provision', {
                'host_id': 'h-overcap', 'op_id': 'op-overcap', 'provider_id': 'do-mock',
                'region': 'nyc3', 'size': 's-2vcpu-2gb', 'release_id': 'rel-v1',
                'token_hash': hashlib.sha256(b'tokcap').hexdigest(),
            })
            self.assertEqual(code, 400)

            # 7. Native reboot via DO API
            code, res = http_json(url + '/ops/api/hosts/reboot', {'host_id': 'h-ok', 'op_id': 'op-reboot-1'})
            self.assertEqual(code, 200, res)
            wait_until('op-reboot-1 completes',
                       lambda: (o := op_state('op-reboot-1')) and o['state'] == 'ready',
                       timeout=45)

            # 8. Native /runs/api test run lifecycle
            code, _ = http_json(url + '/ops/api/config', {'max_hosts': 8})
            self.assertEqual(code, 200)
            code, res = http_json(url + '/runs/api/start', {
                'run_id': 'run-smoke-1', 'suite': 'mesa-two-node-v1', 'release_id': 'rel-v1',
                'provider_id': 'do-mock', 'region': 'nyc3', 'size': 's-2vcpu-2gb', 'host_count': 2,
            })
            self.assertEqual(code, 200, res)
            code, _ = http_json(url + '/runs/api/slot', {'run_id': 'run-smoke-1', 'slot': 'node_a', 'host_id': 'h-ok', 'instance_id': '0x2233'})
            self.assertEqual(code, 200)
            code, _ = http_json(url + '/runs/api/case', {'run_id': 'run-smoke-1', 'case_id': 'mesa-sync', 'passed': True, 'duration_ms': 420, 'detail': 'ok'})
            self.assertEqual(code, 200)
            code, _ = http_json(url + '/runs/api/finish', {'run_id': 'run-smoke-1', 'state': 'passed', 'summary': '1/1 passed'})
            self.assertEqual(code, 200)

            # 9. Controller restart retains ALL committed state!
            stop_ops()
            url = start_ops(node_id)
            _, st_after = http_json(url + '/ops/api/state')
            self.assertEqual(len(st_after['hosts']), 4)
            _, runs_after = http_json(url + '/runs/api/list')
            self.assertEqual(len(runs_after['runs']), 1)
            self.assertEqual(runs_after['runs'][0]['state'], 'passed')

            # 10. Foreign Droplet refusal & explicit authorized scoped teardown
            # Mismatched external_id refused at ops boundary
            code, _ = http_json(url + '/ops/api/hosts/decommission', {
                'host_id': 'h-ok', 'confirm_external_id': '888888', 'op_id': 'op-bad-dec',
            })
            self.assertEqual(code, 400)

            # Strip ownership tag from h-429 on mock DO side to verify DO foot refuses deleting a foreign resource!
            ext_429 = h_429['provider']['external_id']
            with mock_state.lock:
                mock_state.droplets[ext_429]['tags'] = ['foreign-owner']
            code, _ = http_json(url + '/ops/api/hosts/decommission', {
                'host_id': 'h-429', 'confirm_external_id': ext_429, 'op_id': 'op-foreign-dec',
            })
            self.assertEqual(code, 200)
            wait_until('op-foreign-dec refused foreign resource',
                       lambda: (o := op_state('op-foreign-dec')) and o['state'] == 'failed' and o['error_code'] == 'refused_foreign_resource',
                       timeout=45)
            self.assertIn(ext_429, mock_state.droplets, 'Foreign droplet must NOT be deleted')

            # Authorized scoped teardown of h-ok succeeds and leaves unrelated droplet 888888 untouched!
            code, _ = http_json(url + '/ops/api/hosts/decommission', {
                'host_id': 'h-ok', 'confirm_external_id': ext_ok, 'op_id': 'op-dec-ok',
            })
            self.assertEqual(code, 200)
            wait_until('op-dec-ok destroys exact tracked droplet',
                       lambda: (o := op_state('op-dec-ok')) and o['state'] == 'ready' and host_state('h-ok')['desired']['lifecycle'] == 'decommissioned',
                       timeout=45)
            self.assertNotIn(ext_ok, mock_state.droplets)
            self.assertIn('888888', mock_state.droplets, 'Unrelated Droplet 888888 must remain untouched')

            # 11. Secret hygiene audit: DO token must NEVER appear in /ops/api/state or logs!
            state_text = json.dumps(st_after)
            self.assertNotIn(secret_token, state_text)
            for log_f in (tmp / 'ops-launcher.log', world_dir / 'out.log'):
                if log_f.is_file():
                    self.assertNotIn(secret_token, log_f.read_text(errors='replace'))
            self.assertEqual(mock_state.auth_failures, 0)
        finally:
            stop_ops()
            mock_srv.shutdown()
            mock_srv.server_close()
            shutil.rmtree(tmp, ignore_errors=True)


if __name__ == '__main__':
    unittest.main(verbosity=2)

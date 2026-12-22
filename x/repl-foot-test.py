"""REPL effects, transient namespace services and blocking host IO regressions.

Set WISP or run in the dev shell. --cli also checks x/eden and live core reload;
that option needs loopback listener permission. Logs are kept in .check.
"""
import argparse
import array
import fcntl
import os
from pathlib import Path
import select
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import termios
import time

import test_runner as tests

ROOT = tests.ROOT


def stop(process):
    if process.poll() is None:
        os.killpg(process.pid, signal.SIGTERM)
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()


def wait_log(process, path, marker, timeout):
    deadline = time.monotonic() + timeout
    while marker not in path.read_text(errors='replace'):
        assert process.poll() is None, path.read_text(errors='replace')[-6000:]
        assert time.monotonic() < deadline, f'Timed out waiting for {marker}: {path}'
        time.sleep(.02)


def stdio(wisp, library, run):
    tests.copy_snapshot(library, run / 'snap')
    script = '.repl-stdio-test.rvr'
    shutil.copy2(ROOT / 'x/repl-stdio-test.rvr', run / 'src' / script)
    gate = run / 'src/.repl-stdout-gate'
    gate.write_text('pending')
    log_path = run / 'stdio.log'
    with log_path.open('w') as log:
        process = subprocess.Popen([wisp, '--file-root', str(run / 'src'),
            'snap', 'root', '_', script], cwd=run, stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=log, start_new_session=True)
        try:
            wait_log(process, log_path, 'REPL-INPUT-WAIT-PASS', 120)
            # A partial line must remain in the input driver. The controller's
            # successful write above happened while Input was suspended.
            process.stdin.write(b'go')
            process.stdin.flush()
            time.sleep(.1)
            assert 'REPL-OUTPUT-BLOCKED-PASS' not in log_path.read_text()
            process.stdin.write(b'\n')
            process.stdin.flush()
            # Deliberately leave stdout unread: one MiB fills the OS pipe,
            # stalls its writer actor and then fills the bounded subscription.
            wait_log(process, log_path, 'REPL-OUTPUT-QUEUED', 120)
            deadline, stable, previous = time.monotonic() + 10, time.monotonic(), -1
            while True:
                queued = array.array('i', [0])
                fcntl.ioctl(process.stdout, termios.FIONREAD, queued)
                if queued[0] != previous:
                    previous, stable = queued[0], time.monotonic()
                if queued[0] > 0 and time.monotonic() - stable > .3:
                    break
                assert time.monotonic() < deadline, 'stdout never filled'
                time.sleep(.02)
            gate.write_text('full')
            wait_log(process, log_path, 'REPL-OUTPUT-BLOCKED-PASS', 120)
            output, _ = process.communicate(timeout=120)
            assert output == b'> ' + b'z' * 1048576 + b'\n> ', (len(output), output[:100])
            assert tests.verdict(log_path.read_text(), process.returncode)[0], log_path
        finally:
            stop(process)
            process.stdout.close()
            if not process.stdin.closed:
                process.stdin.close()
    print('Real stdin wait and stdout backpressure: namespace writes passed.', flush=True)


def port():
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        return sock.getsockname()[1]


def cli(wisp, run):
    from mount_tools import wire_request
    http, wire = port(), port()
    while wire == http:
        wire = port()
    log_path = run / 'cli.log'
    with log_path.open('w') as log:
        process = subprocess.Popen([sys.executable, str(ROOT / 'x/eden'), '--repl',
            '--port', str(http), '--wire-port', str(wire), '--startup-timeout', '900'],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log,
            env=dict(os.environ, WISP=wisp, _EDEN_NIX_ROOT=str(ROOT)), start_new_session=True)
        def receive(expected, timeout=900):
            output = bytearray()
            deadline = time.monotonic() + timeout
            while bytes(output) != expected:
                assert process.poll() is None, log_path.read_text()[-6000:]
                assert time.monotonic() < deadline, (bytes(output), log_path)
                if select.select([process.stdout], [], [], .1)[0]:
                    chunk = os.read(process.stdout.fileno(), 4096)
                    assert chunk, log_path
                    output.extend(chunk)
                    assert expected.startswith(output), output
        def line(text, expected):
            process.stdin.write(text.encode() + b'\n')
            process.stdin.flush()
            receive(expected.encode() + b'\n> ', 120)
        def command(text):
            process.stdin.write(text.encode() + b'\n')
            process.stdin.flush()
            output = bytearray()
            deadline = time.monotonic() + 120
            while not output.endswith(b'\n> '):
                assert process.poll() is None, log_path.read_text()[-6000:]
                assert time.monotonic() < deadline, (text, output, log_path)
                if select.select([process.stdout], [], [], .1)[0]:
                    chunk = os.read(process.stdout.fileno(), 4096)
                    assert chunk, log_path
                    output.extend(chunk)
                    assert len(output) < 65536, (text, 'unexpectedly large output')
            return output[:-3].decode()
        try:
            receive(b'> ')
            line('(+ 1 2)', '3')
            line('(def x 42)', '42')
            line('(* x 2)', '84')
            line('(invalid-expression)', 'error: invalid expression')
            line('x', '42')
            local = command(':pwd')
            assert local.startswith('/') and local != '/', local
            assert '/sys' in command(':ls /')
            assert command(':cd io/repl') == local + '/io/repl'
            assert '/sys/content' in command(':inspect foot')
            assert 'repl/run' in command(':pp foot')
            printed = command(':ppp foot')
            assert '/sys/content' in printed and printed.endswith(' slots'), printed
            assert command(':cd missing').startswith('error:')
            assert command(':pwd') == local + '/io/repl'
            wait_log(process, log_path, 'Foil editor wire:', 900)
            reloaded = wire_request({'op': 'core/reload'}, wire, timeout=900)
            assert reloaded['ok'], reloaded
            line('x', '42')
            assert command(':pwd') == local + '/io/repl'
            assert '/sys/content' in command(':inspect foot')
            # EOF delivers a final partial line before stopping.
            output, _ = process.communicate(b'x', timeout=30)
            assert process.returncode == 0 and output == b'42\n> ', (process.returncode, output, log_path)
        finally:
            stop(process)
            process.stdout.close()
            if not process.stdin.closed:
                process.stdin.close()
    print('x/eden --repl acceptance and context across core reload passed.', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cli', action='store_true')
    args = parser.parse_args()
    wisp = os.environ.get('WISP') or shutil.which('wisp')
    if not wisp:
        parser.error('Set WISP=/path/to/wisp or enter the dev shell')
    base = tests.stage_modules(wisp, tests.stage(wisp, False, 900),
        ['std', 'plangrm', 'eden', 'foil-bootstrap'], 900)
    library = tests.stage_library(wisp, base, [("repl-tests", {
        "test_fixtures/repl_foot": ROOT / "src/foil/test_fixtures/repl_foot.foil"})], 900)
    run = Path(tempfile.mkdtemp(prefix='repl-foot-', dir=ROOT / '.check'))
    print(f'REPL validation: {run}', flush=True)
    try:
        verify(wisp, library, run, args.cli)
    finally:
        for path in (run / 'snap', run / 'src'):
            if path.is_dir():
                shutil.rmtree(path)


def verify(wisp, library, run, check_cli):
    shutil.copytree(ROOT / 'src', run / 'src')
    tests.copy_snapshot(library, run / 'snap')
    code, completed, seconds = tests.run_process(
        [wisp, '--file-root', str(run / 'src'), 'snap', 'root', '_'], run,
        (ROOT / 'x/repl-foot-test.rvr').read_text(), 120)
    assert tests.verdict(tests.report_log(run / 'out.log'), code, completed)[0], run / 'out.log'
    (run / 'out.log').rename(run / 'effects.log')
    print(f'Evaluation, subscriptions, revisions, restart and namespace progress passed ({seconds:.2f}s).', flush=True)
    shutil.rmtree(run / 'snap')
    tests.copy_snapshot(library, run / 'snap')
    code, completed, seconds = tests.run_process(
        [wisp, '--file-root', str(run / 'src'), 'snap', 'root', '_'], run,
        (ROOT / 'x/repl-namespace-test.rvr').read_text(), 300)
    (run / 'out.log').rename(run / 'namespace.log')
    assert tests.verdict(tests.report_log(run / 'namespace.log'), code, completed)[0], run / 'namespace.log'
    assert 'Read error:' not in (run / 'namespace.log').read_text(), run / 'namespace.log'
    print(f'Namespace commands, paging and consistent all-slot printing passed ({seconds:.2f}s).', flush=True)
    shutil.rmtree(run / 'snap')
    stdio(wisp, library, run)
    if check_cli:
        cli(wisp, run)
    print('REPL-FOOT-CHECK-PASS', flush=True)


if __name__ == '__main__':
    main()

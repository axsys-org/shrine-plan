import hashlib
import json
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent


def pinned_runtime():
    """The runtime that flake.lock pins: `wisp`, built by Nix (nix/eden.nix). A link in .check, named by what
    the build reads, keeps the result from the garbage collector. Nix is asked only when there is no link."""
    files = [ROOT / 'flake.lock', ROOT / 'nix/eden.nix']
    link = ROOT / '.check' / ('eden-runtime-' + hashlib.sha256(b''.join(f.read_bytes() for f in files)).hexdigest()[:16])
    if not link.exists():
        nix = shutil.which('nix')
        if not nix:
            raise RuntimeError('x/eden requires Nix on PATH to build its runtime, or WISP set to a runtime.')
        print('Building Eden’s runtime with Nix…', file=sys.stderr, flush=True)
        link.parent.mkdir(exist_ok=True)
        subprocess.run([nix, '--extra-experimental-features', 'nix-command flakes', 'build',
                        '--file', str(ROOT / 'nix/eden.nix'), '--out-link', str(link)], check=True)
        for old in link.parent.glob('eden-runtime-*'):
            if old != link:
                old.unlink(missing_ok=True)
    return str(link.resolve() / 'bin/wisp')


def terminal_exit_status(returncode, result_path, log_path):
    if returncode:
        return runtime_exit_status(returncode, log_path)
    try:
        result = json.loads(result_path.read_text())
        if result.get('ok') and type(result.get('status')) is int and 0 <= result['status'] <= 255:
            return result['status']
        reason = result.get('error', 'Invalid terminal result')
    except (OSError, ValueError):
        reason = 'Terminal entrypoint did not finish'
    print(f'{reason}. Log: {log_path}', file=sys.stderr, flush=True)
    return 1

def runtime_exit_status(returncode, log_path):
    """Keep a native child failure visible to people and calling tools."""
    if returncode < 0:
        number = -returncode
        try:
            name = signal.Signals(number).name
        except ValueError:
            name = 'unknown signal'
        print(f'Wisp exited due to {name} (signal {number}). Log: {log_path}',
              file=sys.stderr, flush=True)
        return 128 + number
    print(f'Wisp exited with status {returncode}. Log: {log_path}',
          file=sys.stderr, flush=True)
    return returncode


def runtime_failed(output):
    """A start that failed: the runtime printed an error at the top level, or could not open a listener."""
    return bool(re.search(r'^\("ERROR"(?:\s|\))', output, re.M)
                or 'pump: listen failed' in output or 'bind/listen failed' in output)

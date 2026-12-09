#!/usr/bin/env python3
"""Boot the production debugger mounts and exercise their HTTP read/asset checks."""
from pathlib import Path
import socket
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent


def main():
    with socket.socket() as reservation:
        reservation.bind(('127.0.0.1', 0))
        port = reservation.getsockname()[1]
    subprocess.run([str(ROOT / 'extras/x/bundles')], check=True)
    subprocess.run([
        sys.executable, str(ROOT / 'x/check-mounts'), '--mount', 'debugger',
        '--port', str(port), '--compiler', 'none',
        '--startup-timeout', '1800',
    ], cwd=ROOT, check=True)
    print('DEBUGGER-BOOT-PASS', flush=True)


if __name__ == '__main__':
    main()

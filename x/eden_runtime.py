import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def enter_environment(script, argv):
    """Run script again inside the checkout's Nix environment, unless this process is already in it."""
    if os.environ.pop('_EDEN_NIX_ROOT', None) == str(ROOT):
        return
    nix = shutil.which('nix')
    if not nix:
        raise RuntimeError('x/eden requires Nix on PATH to prepare its tools.')
    print('Preparing Eden’s Nix environment…', file=sys.stderr, flush=True)
    # --profile keeps a garbage-collector root in the checkout, so a nix-collect-garbage between boots does not
    # take the environment with it and turn a seconds-long resume into a rebuild.
    (ROOT / '.check').mkdir(exist_ok=True)
    profile = ROOT / '.check/eden-env'
    inputs = [ROOT / 'flake.nix', ROOT / 'flake.lock', *(ROOT / 'nix').glob('*')]
    # A flake reference copies the whole checkout into the Nix store, .check and its snapshots included, each time
    # anything in it changed. So the flake is read only when what it is built from is newer than the saved
    # environment, and every start enters the saved environment.
    # path:, not git: a worktree or a shallow clone has no revCount for a git input.
    develop = [nix, '--extra-experimental-features', 'nix-command flakes', 'develop']
    if not (profile.is_symlink() and all(path.stat().st_mtime <= profile.lstat().st_mtime for path in inputs)):
        subprocess.run([*develop, '--no-update-lock-file', '--profile', str(profile), f'path:{ROOT}#eden',
                        '--command', 'true'], check=True)
        os.utime(profile, follow_symlinks=False)
    os.execvpe(nix, [*develop, str(profile), '--command', 'env', f'_EDEN_NIX_ROOT={ROOT}',
                    f'TMPDIR={tempfile.gettempdir()}', 'python3', str(script), *argv], os.environ)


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

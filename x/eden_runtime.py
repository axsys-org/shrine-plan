import json
import re
import signal
import sys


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

def read_status(status_path):
    """Read the structured lifecycle status event written by Eden, if present."""
    try:
        text = status_path.read_text(errors='replace').strip()
        if not text:
            return None
        data = json.loads(text.splitlines()[-1])
        return data if isinstance(data, dict) else None
    except (OSError, ValueError):
        return None


def status_ready(status, events):
    return bool(status and status.get('event') in events)


def status_failed(status):
    return bool(status and status.get('event') == 'error')


def startup_ready(output, returned_marker, status=None):
    if 'HTTP foot listening' not in output:
        return False
    if status_ready(status, ('ready',)):
        return True
    return bool(
        re.search(r'^\((?:0\s+)?"EDEN-WORLD-READY"(?:\s|\))', output, re.M) or re.search(
        r'^\("' + re.escape(returned_marker) + r'"\s+\(0(?:\s|\))', output, re.M))

def startup_failed(output, returned_marker, status=None):
    # Try returns (0 value) on success and (1 reason) on failure. Eden's entry
    # returns its spawned helm actor ID before the HTTP foot listens.
    # Success is not readiness: the caller must still prove the live listener.
    if status_failed(status):
        return True
    return bool(re.search(r'^\("ERROR"(?:\s|\))', output, re.M)
                or re.search(r'^\("' + re.escape(returned_marker) + r'"\s+\(1(?:\s|\))', output, re.M)
                or 'pump: listen failed' in output or 'bind/listen failed' in output)

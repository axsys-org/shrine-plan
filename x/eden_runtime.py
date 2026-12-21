import signal
import sys
import json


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

import re
def runtime_failed(output):
    """A start that failed: the runtime printed an error at the top level, or could not open a listener."""
    return bool(re.search(r'^\("ERROR"(?:\s|\))', output, re.M)
                or 'pump: listen failed' in output or 'bind/listen failed' in output)

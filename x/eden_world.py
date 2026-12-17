"""Persistent world configuration and the first-checkpoint boundary."""
import json
import os
from pathlib import Path
import secrets


CHECKPOINT = '.eden-checkpoint'
STATUS = '.eden-status.json'


def _status_checkpointed(world, attempt):
    path = Path(world) / 'src' / STATUS
    try:
        text = path.read_text().strip()
        if not text:
            return False
        data = json.loads(text.splitlines()[-1])
        return (isinstance(data, dict)
                and data.get('event') in ('checkpointed', 'ready', 'resumed')
                and data.get('attempt') == attempt)
    except (OSError, ValueError):
        return False


def write_world(world, descriptor):
    """Replace the descriptor atomically; never leave a partially written JSON file."""
    path = Path(world) / 'world.json'
    temporary = path.with_suffix('.json.tmp')
    with temporary.open('w') as output:
        json.dump(descriptor, output)
        output.write('\n')
        output.flush()
        os.fsync(output.fileno())
    temporary.replace(path)


def begin_world(world, mounts, port, node, hands):
    attempt = secrets.token_hex(16)
    write_world(world, dict(mounts=mounts, port=port, node=node, hands=hands,
                           state='initializing', attempt=attempt))
    return attempt


def read_world(world):
    """Recover checkpoint completion before deciding whether to rebuild or resume.

    The runtime writes the attempt token after Save and before starting actors.
    Keeping that receipt in src lets the next launcher recover even if the old
    launcher died before promoting world.json. Read it before refreshing src.
    Descriptors predating explicit lifecycle state remain resumable.
    """
    if world is None or not (Path(world) / 'world.json').is_file():
        return None
    world = Path(world)
    try:
        saved = json.loads((world / 'world.json').read_text())
        mounts, port, node = saved['mounts'], saved['port'], saved['node']
        state = saved.get('state', 'ready')
        if state not in ('initializing', 'ready'):
            raise ValueError('invalid lifecycle state')
        if state == 'initializing':
            attempt = saved['attempt']
            if not isinstance(attempt, str) or not attempt:
                raise ValueError('invalid initialization attempt')
            receipt = world / 'src' / CHECKPOINT
            if ((receipt.is_file() and receipt.read_text() == attempt)
                    or _status_checkpointed(world, attempt)):
                saved['state'] = state = 'ready'
                saved.pop('attempt')
                write_world(world, saved)
        return dict(mounts=list(mounts), port=int(port), node=str(node),
                    hands=list(saved.get('hands', [])), state=state)
    except (ValueError, KeyError, TypeError) as error:
        raise ValueError(f'{world / "world.json"} is not a world descriptor ({error})') from error

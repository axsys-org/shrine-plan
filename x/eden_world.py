"""Persistent world configuration and the first-checkpoint boundary."""
import json
import os
from pathlib import Path
import secrets


# The world's own folder is the runtime's /io. The runtime writes the receipt there.
CHECKPOINT = Path('io') / 'eden' / 'checkpoint'
# The arguments a saved world takes when it resumes. A world kept before 2 takes the older row.
LAUNCH = 2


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
                           state='initializing', attempt=attempt, launch=LAUNCH))
    return attempt


def keep_mounts(world, mounts):
    """Record the mounts a kept world has, once it has started with them."""
    saved = json.loads((Path(world) / 'world.json').read_text())
    if saved['mounts'] != mounts:
        write_world(world, dict(saved, mounts=mounts))


def read_world(world):
    """Recover checkpoint completion before deciding whether to rebuild or resume.

    The runtime writes the attempt token after Save and before starting actors.
    Keeping that receipt in the world's folder lets the next launcher recover
    even if the old launcher died before promoting world.json.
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
            receipt = world / CHECKPOINT
            if receipt.is_file() and receipt.read_text() == attempt:
                saved['state'] = state = 'ready'
                saved.pop('attempt')
                write_world(world, saved)
        return dict(mounts=list(mounts), port=int(port), node=str(node),
                    hands=list(saved.get('hands', [])), state=state,
                    launch=int(saved.get('launch', 1)))
    except (ValueError, KeyError, TypeError) as error:
        raise ValueError(f'{world / "world.json"} is not a world descriptor ({error})') from error

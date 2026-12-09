"""What the launcher reads of mounts: their folders, for the runtime's file table and for staging."""
from dataclasses import dataclass
import json
from pathlib import Path


def runtime_literal(value):
    """Encode descriptor strings as bytes, independent of Reaver's cord lexer."""
    if isinstance(value, str):
        data = value.encode('utf-8')
        if b'\0' in data:
            raise ValueError('Mount arguments cannot contain NUL')
        chunks = [str(int.from_bytes(data[i:i + 256], 'little'))
                  for i in range(0, len(data), 256)]
        return '(strcat [' + ' '.join(chunks) + '])'
    if isinstance(value, (tuple, list)):
        return '[' + ' '.join(runtime_literal(item) for item in value) + ']'
    if isinstance(value, int):
        return str(value)
    raise ValueError(f'Unsupported mount argument: {type(value).__name__}')


@dataclass(frozen=True)
class Mount:
    name: str
    root: Path
    manifest: dict


def catalog(root):
    """Every mount in a folder of mounts, by name, with what its descriptor says. The world reads the same file
    and judges it."""
    return {path.parent.name: Mount(path.parent.name, path.parent, json.loads(path.read_text()))
            for path in sorted((Path(root).resolve() / 'mounts').glob('*/mount.json'))}


def select(root, names):
    """The named mounts and the mounts they depend on, a dependency before its consumer."""
    available = catalog(root)
    active, order = [], []
    def visit(name):
        if name in active:
            raise ValueError('Cyclic mount dependency: ' + ' -> '.join(active + [name]))
        if any(m.name == name for m in order):
            return
        if name not in available:
            raise ValueError(f'Unknown mount: {name}')
        active.append(name)
        for dependency in available[name].manifest.get('dependencies', []):
            visit(dependency)
        active.pop()
        order.append(available[name])
    for name in names:
        visit(name)
    return order


def held_world(world):
    """What a kept world says of itself. The world writes io/eden/world once it is saved: its name, its port and
    its mounts. The launcher keeps no record of its own."""
    path = Path(world) / 'io/eden/world' if world else None
    if not path or not path.is_file():
        return None
    try:
        held = json.loads(path.read_text())
        return dict(node=str(held['node']).lstrip('/'), port=int(held['port']), mounts=[str(m) for m in held['mounts']])
    except (ValueError, KeyError, TypeError) as error:
        raise ValueError(f'{path} is not what a world writes of itself ({error})') from error


def file_mounts(source, extras, io, granted=()):
    """The runtime's file table: the kernel sources, the mounts, the folders granted by name, and the world's
    own folder. Each is read where it is; nothing is copied."""
    table = [('/' + folder.name, folder) for folder in sorted(Path(source).iterdir()) if folder.is_dir()]
    table += [('/mounts', Path(extras) / 'mounts'), ('/io', io)]
    table += [('/source/' + name, folder) for name, folder in granted]
    return [part for path, folder in table for part in ('--file-mount', f'{path}={folder}')]

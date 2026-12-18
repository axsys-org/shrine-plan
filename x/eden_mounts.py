"""What the launcher does for mounts on the host: run their host hooks and give the runtime its file table."""
from dataclasses import dataclass
import importlib.util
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
    """Every mount in a folder of mounts, by name, with what its descriptor says. The launcher reads a descriptor
    only to prepare the host. The world reads the same file and judges it."""
    return {path.parent.name: Mount(path.parent.name, path.parent, json.loads(path.read_text()))
            for path in sorted((Path(root).resolve() / 'mounts').glob('*/mount.json'))}


def select(root, names, *, installed=()):
    """The mounts that a launch prepares on the host, a dependency before its consumer."""
    available = catalog(root)
    active, order = [], []
    def visit(name):
        if name in active:
            raise ValueError('Cyclic mount dependency: ' + ' -> '.join(active + [name]))
        if any(m.name == name for m in order):
            return
        if name not in available:
            if name in installed:
                return  # The world can resolve this tape without its former folder.
            raise ValueError(f'Unknown mount: {name}')
        active.append(name)
        for dependency in available[name].manifest.get('dependencies', []):
            visit(dependency)
        active.pop()
        order.append(available[name])
    for name in names:
        visit(name)
    for mount in order:
        host = hook_module(mount)
        if host and hasattr(host, 'validate'):
            host.validate(mount.manifest)
    return order


def hook_module(mount):
    name = mount.manifest.get('host')
    if not name:
        return None
    if Path(name).name != name:
        raise ValueError(f'{mount.name}: host entrypoint must be in the flat bag')
    spec = importlib.util.spec_from_file_location('eden_extra_' + mount.name, mount.root / name)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def prepare(mounts, work, check, cleanup, context):
    """Host hooks own their build/companion lifecycle through an ExitStack."""
    result = []
    for mount in mounts:
        module = hook_module(mount)
        args = []
        if module and hasattr(module, 'prepare'):
            folder, args = module.prepare(mount.root, work / mount.name, check, cleanup, context)
            # The world reads a mount where it is. A hook that builds files builds them there.
            if Path(folder).resolve() != mount.root.resolve():
                raise ValueError(f'{mount.name}: the host hook must leave the mount in its own folder')
        result.append((mount, mount.root.resolve(), args, module))
    return result


def host_arguments(prepared):
    """What the launcher hands the world for each mount: its name and this run's
    host arguments. The world reads the descriptor from the mount's folder."""
    return [[mount.name, args] for mount, _, args, _ in prepared]


def file_mounts(source, extras, io):
    """The runtime's file table: the kernel sources, the mounts, and the world's
    own folder. Each is read where it is; nothing is copied."""
    table = [('/' + folder.name, folder) for folder in sorted(Path(source).iterdir()) if folder.is_dir()]
    folders = Path(extras) / 'mounts'
    if folders.is_dir():
        table.append(('/mounts', folders))
    table.append(('/io', io))
    return [part for path, folder in table for part in ('--file-mount', f'{path}={folder}')]

"""Resolve versioned flat mount bags. This module has no application policy."""
from dataclasses import dataclass
import importlib.util
import json
from pathlib import Path
import re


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
    folder = Path(root).resolve() / 'mounts'
    result = {}
    for path in sorted(folder.glob('*/mount.json')):
        data = json.loads(path.read_text())
        name = data.get('name')
        if data.get('version') != 1 or name != path.parent.name or not re.fullmatch(r'[a-z][a-z0-9_-]*', name or ''):
            raise ValueError(f'Invalid mount descriptor: {path}')
        if not isinstance(data.get('dependencies', []), list) or any(
                not isinstance(dep, str) or not re.fullmatch(r'[a-z][a-z0-9_-]*', dep)
                for dep in data.get('dependencies', [])):
            raise ValueError(f'{name}: invalid dependencies')
        for route in data.get('routes', []):
            if not isinstance(route, str) or not route.startswith('/') or '?' in route or '#' in route:
                raise ValueError(f'{name}: invalid route prefix')
        for key in ('modules', 'assets'):
            if not isinstance(data.get(key, {}), dict):
                raise ValueError(f'{name}: {key} must be an object')
        if any(not re.fullmatch(r'[A-Za-z0-9_/-]+', module) or '..' in module
               for module in data.get('modules', {})):
            raise ValueError(f'{name}: invalid logical module name')
        leaves = list(data.get('modules', {}).values()) + list(data.get('assets', {}).values())
        for unit in data.get('grove', []):
            leaves.extend(unit['files'])
        for leaf in leaves:
            if not isinstance(leaf, str) or Path(leaf).name != leaf or leaf in ('.', '..'):
                raise ValueError(f'{name}: mount files must be flat: {leaf!r}')
        for key in ('activate', 'http', 'start', 'terminal', 'publish', 'install'):
            hook = data.get(key)
            if hook and (not isinstance(hook, dict) or
                         not isinstance(hook.get('module'), str) or not hook['module'] or
                         not isinstance(hook.get('entry'), list) or not hook['entry'] or
                         not all(isinstance(part, str) and part for part in hook['entry'])):
                raise ValueError(f'{name}: invalid {key} entrypoint')
        result[name] = Mount(name, path.parent, data)
    return result


def select(root, names):
    """The mounts that a launch prepares on the host, a dependency before its
    consumer. The world itself judges whether mounts fit together."""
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
    table += [('/mounts', Path(extras) / 'mounts'), ('/io', io)]
    return [part for path, folder in table for part in ('--file-mount', f'{path}={folder}')]

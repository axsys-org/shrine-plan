"""Run a world with what its mounts need on the host.

x/eden only starts a world. A mount may name a Python file (`host` in mount.json) for work that the world cannot
do: build files into the mount's folder, run a companion process and hand its address to the mount's service, or
check the running world. This tool runs those hooks around x/eden. It also serves the Foil editor wire with live
reload (--wire-port) and runs the mounts' checks against a disposable world (--check). Every other argument is
x/eden's.
"""
import argparse
from contextlib import ExitStack, redirect_stdout
import fcntl
import importlib.util
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
from eden_mounts import catalog, select, held_world
from eden_runtime import ROOT, enter_environment

OWN = {'--check': 0, '--wire-port': 1, '--request-timeout': 1}


def hook_module(mount):
    name = mount.manifest.get('host')
    if not name:
        return None
    if Path(name).name != name:
        raise ValueError(f'{mount.name}: the host file must be in the mount\'s own folder')
    spec = importlib.util.spec_from_file_location('eden_extra_' + mount.name, mount.root / name)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def prepare(mounts, work, check, cleanup, context):
    """Run each mount's host hook. A hook owns its build and its companion's lifetime through the ExitStack, and
    answers the host arguments of the mount's service."""
    result = []
    for mount in mounts:
        module = hook_module(mount)
        if module and hasattr(module, 'validate'):
            module.validate(mount.manifest)
        args = []
        if module and hasattr(module, 'prepare'):
            folder, args = module.prepare(mount.root, work / mount.name, check, cleanup, context)
            # The world reads a mount where it is. A hook that builds files builds them there.
            if Path(folder).resolve() != mount.root.resolve():
                raise ValueError(f'{mount.name}: the host hook must leave the mount in its own folder')
        result.append((mount, [str(arg) for arg in args], module))
    return result


def without_own(argv):
    """The arguments that are x/eden's."""
    out, skip = [], 0
    for item in argv:
        if skip:
            skip -= 1
        elif item.split('=', 1)[0] in OWN:
            skip = 0 if '=' in item else OWN[item]
        else:
            out.append(item)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0], allow_abbrev=False,
                                     epilog='Every other argument is given to x/eden.')
    parser.add_argument('--check', action='store_true', help="run the mounts' checks against a disposable world")
    parser.add_argument('--wire-port', type=int,
                        help='serve Foil editor requests and live mount save/reload on this loopback port')
    parser.add_argument('--request-timeout', type=int, default=120)
    parser.add_argument('--source', '--mount', dest='mount', action='append', default=[], help=argparse.SUPPRESS)
    parser.add_argument('--terminal', help=argparse.SUPPRESS)
    parser.add_argument('--repl', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--world', type=Path, help=argparse.SUPPRESS)
    parser.add_argument('--extras-root', type=Path, help=argparse.SUPPRESS)
    parser.add_argument('--node', help=argparse.SUPPRESS)
    parser.add_argument('--startup-timeout', type=int, default=2400, help=argparse.SUPPRESS)
    parser.add_argument('--compiler', default='P6', help=argparse.SUPPRESS)
    argv = sys.argv[1:]
    cut = argv.index('--') if '--' in argv else len(argv)
    head, tail = argv[:cut], argv[cut:]
    args, _ = parser.parse_known_args(head)
    terminal_mode = bool(args.terminal or args.repl)
    console = sys.stderr if terminal_mode else sys.stdout
    signal.signal(signal.SIGTERM, lambda *ignored: sys.exit(143))
    try:
        if args.check and (args.world or terminal_mode):
            raise ValueError('--check runs a disposable HTTP world: it cannot be combined with --world, '
                             '--terminal or --repl')
        if args.request_timeout <= 0:
            raise ValueError('--request-timeout must be positive')
        extras = (args.extras_root or ROOT / 'extras').resolve()
        held = held_world(args.world.resolve()) if args.world else None
        if held and args.wire_port is not None:
            raise ValueError('A saved world opens no editor wire; --wire-port needs a new world')
        # A host hook belongs to a mount of this checkout. A folder granted from elsewhere (NAME=DIR) has none.
        names = (held['mounts'] if held else []) + args.mount + ([args.terminal] if args.terminal else [])
        known = catalog(extras)
        selected = select(extras, [name for name in dict.fromkeys(names) if name in known])
        enter_environment(ROOT / 'x/eden-host', argv)
        # The hooks write in the world's folder, so this tool makes the folder of a world that is kept nowhere.
        world = args.world.resolve() if args.world else Path(tempfile.mkdtemp(prefix='shrine-eden-'))
        with ExitStack() as cleanup:
            ended_well = []
            def dispose(kind, error, trace):
                stopped = kind is KeyboardInterrupt or (kind is SystemExit and error.code == 143)
                if ended_well or stopped:
                    shutil.rmtree(world, ignore_errors=True)
            if not args.world:
                cleanup.push(dispose)
            io = world / 'io'
            (io / 'eden').mkdir(parents=True, exist_ok=True)
            lock = cleanup.enter_context((world / 'host.lock').open('a'))
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                raise ValueError(f'This world is already running: {world}')
            shutil.rmtree(world / 'host', ignore_errors=True)
            # What a mount's host hook may know of this launch.
            context = {'node': held['node'] if held else (args.node or '0x11'), 'timeout': args.startup_timeout,
                       'io': str(io), 'world': str(world), 'kept': bool(args.world),
                       'mounts': [m.name for m in selected], 'request_timeout': args.request_timeout}
            with redirect_stdout(console):
                prepared = prepare(selected, world / 'host', args.check, cleanup, context)
            environment = dict(os.environ, _EDEN_NIX_ROOT=str(ROOT))
            control = None
            if args.wire_port is not None:
                from mount_wire import MountWire, EdenMountBridge
                from foil_wire import Compiler, Server
                control = cleanup.enter_context(EdenMountBridge(max(args.request_timeout, args.startup_timeout)))
                environment['EDEN_CONTROL'] = f'{control.port}:{control.token}'
            ready = io / 'eden/ready'
            ready.unlink(missing_ok=True)
            given = [part for mount, texts, _ in prepared for text in texts for part in ('--arg', f'{mount.name}={text}')]
            child = subprocess.Popen([sys.executable, str(ROOT / 'x/eden'), *without_own(head),
                                      *([] if args.world else ['--world', str(world)]), *given, *tail], env=environment)
            def stop():
                if child.poll() is None:
                    child.terminate()
                    try:
                        child.wait(timeout=30)
                    except subprocess.TimeoutExpired:
                        child.kill()
                        child.wait()
            cleanup.callback(stop)
            # The world says in its own folder that it serves, and where.
            def serving():
                said = held_world(world) if ready.exists() else None
                try:
                    with socket.create_connection(('127.0.0.1', said['port']), timeout=.2):
                        return said
                except (OSError, TypeError):
                    return None
            said = serving()
            while not said:
                if child.poll() is not None:
                    # A terminal entry may finish before the world serves.
                    if not child.returncode:
                        ended_well.append(True)
                    return child.returncode
                time.sleep(.25)
                said = serving()
            url, node = f'http://127.0.0.1:{said["port"]}', said['node']
            for mount, _, host in prepared:
                if host and hasattr(host, 'ready'):
                    host.ready(url, context)
            if control:
                runtime = os.environ.get('WISP') or shutil.which('wisp')
                with redirect_stdout(console):
                    wire = Compiler(runtime, ROOT / 'src', selected, args.startup_timeout, args.compiler)
                cleanup.callback(wire.close)
                # A host hook may build files into its mount's folder. It runs again before each reload.
                scans = {mount.name: (lambda scan=host.scan, root=mount.root.resolve(): scan(root, root))
                         for mount, _, host in prepared if host and hasattr(host, 'scan')}
                server = cleanup.enter_context(Server(args.wire_port, MountWire(wire, selected, control,
                                                                               args.startup_timeout, scans)))
                threading.Thread(target=server.serve_forever, daemon=True).start()
                cleanup.callback(server.shutdown)
                print(f'Foil editor wire: 127.0.0.1:{args.wire_port} '
                      f'(isolated compiler, live mount controls); log: {wire.work}/out.log', file=console, flush=True)
            if args.check:
                try:
                    urllib.request.urlopen(url + '/__eden_unregistered__', timeout=args.request_timeout)
                except urllib.error.HTTPError as error:
                    if error.code != 404:
                        raise
                else:
                    raise RuntimeError('Unregistered route did not return 404')
                for mount, _, host in prepared:
                    if host and hasattr(host, 'check'):
                        print(f'Checking mount: {mount.name}', flush=True)
                        try:
                            host.check(url, node, args.request_timeout)
                        except urllib.error.HTTPError as error:
                            raise RuntimeError(f'{mount.name}: {error.code} at {error.url}: '
                                               f'{error.read().decode(errors="replace")[:1200]}') from error
                print('Eden checks passed.', flush=True)
                ended_well.append(True)
                return 0
            status = child.wait()
            if not status:
                ended_well.append(True)
            return status
    except KeyboardInterrupt:
        return 130
    except (ValueError, RuntimeError, OSError, subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    raise SystemExit(main())

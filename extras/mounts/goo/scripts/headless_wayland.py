"""Private Sway compositor for native component and latency replays."""
from contextlib import ExitStack, contextmanager
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time


def wait_for(check, process, description, timeout=120):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f'Process exited with {process.returncode} waiting for {description}')
        result = check()
        if result:
            return result
        time.sleep(.05)
    raise TimeoutError(description)


def prepared_viewport(trace, process, width):
    """Read a completed viewport packet before timing begins."""
    def latest():
        if trace.exists():
            for line in reversed(trace.read_bytes().splitlines()):
                if line.endswith(b'}'):
                    scene = json.loads(line)
                    if scene['event']['width'] == width:
                        return scene
    return wait_for(latest, process, f'Foil viewport at width {width}', 30)


@contextmanager
def running(command, env, logfile):
    with logfile.open('w') as log, subprocess.Popen(command, env=env, stdout=log, stderr=log) as p:
        try:
            yield p
        finally:
            if p.poll() is None:
                p.terminate()
                try:
                    p.wait(timeout=20)
                except subprocess.TimeoutExpired:
                    p.kill()
                    p.wait()


@contextmanager
def private_seat(sway, swaymsg, hz, log, *, compositor_library=None, wlroots_library=None, isolate_bus=False):
    with tempfile.TemporaryDirectory(prefix='petafab-check-seat-') as directory, ExitStack() as resources:
        seat = Path(directory)
        env = dict(os.environ, XDG_RUNTIME_DIR=directory, WLR_BACKENDS='headless',
                   WLR_HEADLESS_OUTPUTS='1', WLR_LIBINPUT_NO_DEVICES='1', SDL_VIDEO_DRIVER='wayland')
        for key in ('DISPLAY', 'WAYLAND_DISPLAY', 'SWAYSOCK', 'WAYLAND_DEBUG'):
            env.pop(key, None)
        if isolate_bus:
            # Keep clipboard/portal traffic and desktop-service activation off the user's session.
            for key in ('HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_STARTER_ADDRESS', 'AT_SPI_BUS_ADDRESS'):
                env.pop(key, None)
            bus_socket = seat / 'bus'
            address = 'unix:path=' + str(bus_socket)
            bus_config = seat / 'bus.conf'
            bus_config.write_text(
                '<busconfig><type>session</type><listen>' + address + '</listen><auth>EXTERNAL</auth>'
                '<policy context="default"><allow send_destination="*"/><allow receive_sender="*"/>'
                '<allow own="*"/></policy></busconfig>')
            env.update(DBUS_SESSION_BUS_ADDRESS=address, XDG_CURRENT_DESKTOP='sway', BROWSER='/bin/false')
            bus = resources.enter_context(running(['dbus-daemon', '--nofork', '--config-file=' + str(bus_config)],
                                                  env, seat / 'bus.log'))
            wait_for(bus_socket.is_socket, bus, 'isolated session bus', 5)
        config = seat / 'config'
        config.write_text(f'xwayland disable\nswaybg_command -\noutput HEADLESS-1 mode --custom 640x760@{hz}Hz scale 1\n'
                          'default_border none\ndefault_floating_border none\n')
        compositor_env = env
        if compositor_library or wlroots_library:
            # Instrument an unprivileged copy. Some distributions give Sway
            # file capabilities, which disable loader instrumentation.
            source = shutil.which(sway)
            sway = seat / 'sway-diagnostic'
            shutil.copyfile(source, sway)
            sway.chmod(0o700)
            compositor_env = dict(env)
            if compositor_library:
                compositor_env.update(LD_PRELOAD=str(compositor_library.resolve(strict=True)),
                                      PETAFAB_COMPOSITOR_TRACE=str(log.with_name('compositor-phases.txt').resolve()))
            if wlroots_library:
                library = wlroots_library.resolve(strict=True)
                compositor_env['LD_LIBRARY_PATH'] = str(library.parent)
        with running([sway, '-c', config], compositor_env, log) as compositor:
            def sockets():
                wl = next((p for p in seat.glob('wayland-*') if p.is_socket()), None)
                ipc = next(seat.glob('sway-ipc*.sock'), None)
                return (wl.name, str(ipc)) if wl and ipc else None
            env['WAYLAND_DISPLAY'], env['SWAYSOCK'] = wait_for(sockets, compositor, 'private seat', 15)
            if wlroots_library:
                mappings = Path(f'/proc/{compositor.pid}/maps').read_text().splitlines()
                if not any(line.endswith(' ' + str(library)) for line in mappings):
                    raise RuntimeError(f'Sway did not load {library}')
                log.with_name('wlroots.json').write_text(json.dumps(dict(
                    library=str(library), sha256=hashlib.sha256(library.read_bytes()).hexdigest())) + '\n')
            outputs = json.loads(subprocess.check_output([swaymsg, '-r', '-t', 'get_outputs'], env=env))
            if (len(outputs) != 1 or outputs[0]['name'] != 'HEADLESS-1'
                    or outputs[0]['current_mode'] != {'width': 640, 'height': 760, 'refresh': hz * 1000}):
                raise RuntimeError(f'Unexpected headless output mode: {outputs}')
            yield env


def measure_capture(env, swaymsg, probe, crop, pairs, warmups, output, *mode):
    def command(*args):
        return subprocess.check_output(args, env=env)

    tree = json.loads(command(swaymsg, '-rt', 'get_tree'))
    pending = [tree]
    while pending:
        window = pending.pop()
        if window.get('focused') and window.get('pid'):
            break
        pending.extend(window['nodes'] + window['floating_nodes'])
    else:
        raise RuntimeError('No focused benchmark window')
    devices = set()
    for fd in Path(f"/proc/{window['pid']}/fd").iterdir():
        try:
            target = os.readlink(fd)
        except FileNotFoundError:
            continue
        if target.startswith('/dev/dri/'):
            devices.add(target)
    cpu_pressure = Path('/proc/pressure/cpu')
    pressure_before = cpu_pressure.read_text().splitlines()[0] if cpu_pressure.exists() else None
    samples = json.loads(command(probe, *map(str, (*crop, pairs, warmups)), *mode))
    if pressure_before:
        samples['cpu_pressure'] = [pressure_before, cpu_pressure.read_text().splitlines()[0]]
    samples['window'] = dict(title=window['name'], rect=window['rect'], fullscreen=window['fullscreen_mode'],
                             drm_devices=sorted(devices))
    samples['output'] = json.loads(command(swaymsg, '-rt', 'get_outputs'))[0]['current_mode']
    samples['vk_driver_files'] = env.get('VK_DRIVER_FILES')
    output.write_text(json.dumps(samples, indent=2) + '\n')

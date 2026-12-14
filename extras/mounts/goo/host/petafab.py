"""Common process lifetime for Petafab's local Goo workers and native window."""
from contextlib import contextmanager
import os
from pathlib import Path
import shutil
import signal
import subprocess
import time

ROOT = Path(__file__).resolve().parents[4]
PACKAGE = Path(__file__).resolve().parents[1]


def add_renderer_options(parser):
    parser.add_argument("--petafab", type=Path, default=ROOT.parent / "NoGraphicsAPI")
    parser.add_argument("--renderer", type=Path, help="path to the built example_goo_atlas binary")
    parser.add_argument("--fullscreen", action="store_true")


def add_options(parser):
    add_renderer_options(parser)
    parser.add_argument("--wisp", default=os.getenv("WISP") or shutil.which("wisp"))


def renderer_path(parser, args, *, needs_wisp=True):
    path = args.renderer or args.petafab / "build-goo/examples/goo_atlas/example_goo_atlas"
    if needs_wisp and hasattr(args, "wisp") and not args.wisp:
        parser.error("provide Wisp via --wisp")
    if not path.is_file():
        parser.error("provide the built Petafab executable via --renderer")
    return path.resolve()


def wrapping_workers(gui, motion):
    import sys
    return [([sys.executable, PACKAGE/'scripts/gui_worker.py',gui,'--width','160'],gui),
            ([sys.executable, PACKAGE/'scripts/motion_sampler.py',motion,'--policy',
              'goo_app/gui_demo','goo_gui_demo','transition'],motion)]


@contextmanager
def resident_workers(workers, env):
    def stop(signum, frame):
        raise SystemExit(128 + signum)

    previous = signal.signal(signal.SIGTERM, stop)
    children = []
    try:
        for command, _ in workers:
            children.append(subprocess.Popen(command, env=env, start_new_session=True))
        while not all(sock.is_socket() for _, sock in workers):
            for child in children:
                if child.poll() is not None:
                    raise RuntimeError(f"worker exited before opening its socket ({child.returncode})")
            time.sleep(0.05)
        yield
    finally:
        for child in reversed(children):
            try:
                os.killpg(child.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
            try:
                child.wait(timeout=3)
            except subprocess.TimeoutExpired:
                os.killpg(child.pid, signal.SIGKILL)
                child.wait()
        signal.signal(signal.SIGTERM, previous)


def window(command, env):
    child = subprocess.Popen(command, env=env)
    try:
        return child.wait()
    finally:
        if child.poll() is None:
            child.terminate()
            child.wait()

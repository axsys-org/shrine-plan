"""Check that a settled Petafab window stops submitting Wayland buffers.

Run on an unobstructed Wayland output and leave the window untouched during
the sample. A resize, exposure or edit legitimately requests another frame.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time


GUI = Path(__file__).resolve().parents[1] / "bin/petafab-gui"
XDG_SURFACE = re.compile(rb"get_xdg_surface\(new id xdg_surface[#@](\d+), wl_surface[#@](\d+)\)")
TOPLEVEL = re.compile(rb"xdg_surface[#@](\d+)\.get_toplevel\(")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--renderer", type=Path, help="built example_goo_atlas executable")
    parser.add_argument("--wisp", type=Path, help="Foil runtime (defaults to the launcher's WISP)")
    args = parser.parse_args()
    command = [str(GUI)]
    for key, value in vars(args).items():
        if value is not None:
            command.extend(["--" + key, str(value)])
    env = dict(os.environ, WAYLAND_DEBUG="client", SDL_VIDEO_DRIVER="wayland")
    with tempfile.TemporaryDirectory(prefix="petafab-idle-") as tmp:
        path = Path(tmp) / "wayland.log"
        with path.open("wb") as log, subprocess.Popen(command, env=env, stdout=log, stderr=log) as process:
            try:
                deadline = time.monotonic() + 240
                while time.monotonic() < deadline:
                    trace = path.read_bytes()
                    if process.poll() is not None:
                        raise RuntimeError("GUI exited before sampling:\n" + trace[-1500:].decode(errors="replace"))
                    top = TOPLEVEL.search(trace)
                    if top:
                        surface = dict(XDG_SURFACE.findall(trace)).get(top[1])
                        if surface:
                            attach = re.compile(rb"wl_surface[#@]" + surface + rb"\.attach\(wl_buffer[#@]")
                            if attach.search(trace):
                                break
                    time.sleep(.1)
                else:
                    raise RuntimeError("GUI did not present its first Wayland buffer")
                time.sleep(1)
                start = path.stat().st_size
                time.sleep(3)
                if process.poll() is not None:
                    raise RuntimeError("GUI exited during the idle sample")
                with path.open("rb") as trace:
                    trace.seek(start)
                    count = len(attach.findall(trace.read()))
                print(f"Top-level buffer submissions in 3 idle seconds: {count}")
                if count:
                    raise SystemExit(1)
            finally:
                process.terminate()


if __name__ == "__main__":
    main()

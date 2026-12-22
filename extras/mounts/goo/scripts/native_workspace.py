"""Test I/O only. The native driver owns the window, PLAN roots, layout and all edits."""
from contextlib import contextmanager
from functools import cache
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[4]
FONTS = ROOT / "extras/mounts/explorer"
BUILD = Path(os.getenv("GOO_HOST_BUILD", ROOT / ".check/goo-host")).resolve()
SCRATCH = tempfile.TemporaryDirectory(prefix='goo-window-')


class WindowRejected(RuntimeError):
    """The host deliberately rejected a frame, rather than crashing."""


def workload(name, args, output=None):
    path = output or Path(SCRATCH.name) / f'{name}.json'
    subprocess.run([Path(__file__).resolve().parents[1] / 'host/export-pin', path,
                    'goo_app/workspace_tests', f'goo_workspace_tests/{name}', '--text'],
                   check=True, env=dict(os.environ, FOIL_MOUNT='goo', FOIL_TEXT_ARGS=json.dumps(args)))
    return json.loads(path.read_text())


@cache
def probe():
    path = Path(SCRATCH.name) / 'workspace-probe'
    if not (BUILD / 'workspace.so').is_file():
        raise RuntimeError('Run goo/host/build-workspace first or set GOO_HOST_BUILD to the native package')
    gpu = Path(os.getenv("PETAFAB_ROOT", ROOT.parent / 'NoGraphicsAPI'))
    subprocess.run([os.getenv('CXX', 'c++'), '-std=c++20', '-O2', '-I', gpu / 'examples/goo_atlas/shrine',
                    '-I', gpu / 'include', Path(__file__).with_name('workspace-probe.cpp'),
                    '-L', BUILD, '-l:workspace.so', f'-Wl,-rpath,{BUILD}', '-o', path,
                    *shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'sdl3'], text=True))],
                   check=True)
    return path


@contextmanager
def window(url, *, trace=False, recipes=None):
    with tempfile.TemporaryDirectory(dir=SCRATCH.name) as d:
        report = Path(d) / 'page.jsonl'
        capture = Path(d) / 'trace.jsonl'
        env = dict(os.environ, GOO_WORKSPACE_URL=url, GOO_WORKSPACE_PIN=str(BUILD / 'host.pin.json'),
                   PETAFAB_FONT_DIR=str(FONTS), GOO_WINDOW_DRIVER=str(BUILD / 'workspace.so'),
                   PETAFAB_PAGE_REPORT=str(report), GOO_STORY='', GOO_WORKSPACE_TRACE=str(capture) if trace else '')
        env.setdefault('PL_HEAP_HUGE', '0')
        env['PETAFAB_RECIPE_DIR'] = str(recipes or env.get('PETAFAB_RECIPE_DIR', ROOT / '.check/petafab-recipes'))
        report.touch()
        capture.touch()
        with report.open() as stats, capture.open() as frames, tempfile.TemporaryFile() as errors, subprocess.Popen(
                [probe()], text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors, env=env) as child:
            exited = False

            def event(kind, **args):
                nonlocal exited
                child.stdin.write(json.dumps(dict(type=kind, **args)) + '\n')
                child.stdin.flush()
                line = child.stdout.readline()
                if not line:
                    status = child.wait(timeout=15)
                    errors.seek(max(0, errors.tell() - 1000))
                    message = errors.read().decode(errors='replace').strip()
                    exited = True
                    if status == 1:
                        raise WindowRejected(message)
                    raise RuntimeError(f'Workspace probe exited {status}: {message}')
                reply = json.loads(line)
                if trace:
                    reply.update(json.loads(frames.readline()))
                reply['metrics'] = [json.loads(v) for v in stats]
                return reply

            try:
                yield event
            finally:
                child.stdin.close()
                if child.wait(timeout=15) and not exited:
                    raise RuntimeError('Workspace probe failed')

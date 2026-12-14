"""Load one immutable Foil pin. Each object holds a separate rooted PLAN session."""
from base64 import b64decode
from ctypes import PyDLL, c_char_p, c_size_t, c_uint32, c_void_p, py_object
import json
import os
from pathlib import Path
from subprocess import run
from threading import RLock
from weakref import finalize

from prepared_workspace import WorkspaceError


PACKAGE = Path(__file__).resolve().parents[1]
CACHE = Path(os.environ.get('GOO_WORKSPACE_BUILD', PACKAGE.parents[2] / '.check/goo-workspace'))
_lock = RLock()
_available = []
_lib = None


def _load():
    # Like the gallery, the first launch builds the pin. A packaged provider
    # can point GOO_WORKSPACE_BUILD at prebuilt artifacts.
    pin = CACHE / 'workspace.pin.json'
    library = CACHE / 'session.so'
    if not (pin.is_file() and library.is_file()) or (
            'GOO_WORKSPACE_BUILD' not in os.environ and
            any(p.stat().st_mtime_ns > pin.stat().st_mtime_ns for p in (
                PACKAGE/'workspace.foil', PACKAGE/'virtual_list.foil', PACKAGE/'wasm/enki-session.c',
                PACKAGE/'host/session.c', PACKAGE/'host/session.nix', PACKAGE.parents[2]/'flake.lock'))):
        run([PACKAGE / 'host/build-session', CACHE], check=True)
    program = json.loads(pin.read_bytes())
    if program['format'] != 'enki-silo-bundle-v1' or program['entry'] != 'goo_workspace/compiled':
        raise WorkspaceError('Rebuild the compiled Goo workspace pin with host/build-session')
    lib = PyDLL(str(library))
    lib.goo_create.restype = c_void_p
    lib.goo_destroy.argtypes = lib.goo_error.argtypes = (c_void_p,)
    lib.goo_destroy.restype = None
    lib.goo_open.argtypes = c_void_p, c_char_p, c_size_t, c_char_p
    lib.pin_step_value.argtypes = c_void_p, c_uint32, py_object, py_object, py_object, py_object, c_uint32, c_uint32, c_uint32
    lib.pin_step_value.restype = py_object
    lib.pin_commit.argtypes = lib.pin_reset.argtypes = c_void_p, c_uint32
    lib.goo_error.restype = c_char_p
    lib.pin_commit.restype = lib.pin_reset.restype = None
    payload = b64decode(program['bundle'], validate=True)
    lib.vm = lib.goo_create()
    finalize(lib, lib.goo_destroy, lib.vm)
    if lib.goo_open(lib.vm, payload, len(payload), bytes.fromhex(program['root'])):
        raise WorkspaceError(lib.goo_error(lib.vm).decode())
    return lib


def _release(slot):
    with _lock:
        _lib.pin_reset(_lib.vm, slot)
        _available.append(slot)


class Session:
    _next = 0
    _transitions = None

    def __init__(self):
        global _lib
        with _lock:
            if _lib is None:
                _lib = _load()
            if _available:
                self.slot = _available.pop()
            else:
                self.slot = Session._next
                Session._next += 1
            self._release = finalize(self, _release, self.slot)

    def transitions(self):
        # One immutable decision table per loaded pin, shared by all panes.
        with _lock:
            if Session._transitions is None:
                limit, lf, cr, focus, change = self.send('transitions')
                if len(focus) != 4 or len(change) != 64:
                    raise WorkspaceError('Incompatible virtual field transitions')
                Session._transitions = limit, lf, cr, tuple(focus), tuple(change)
            return Session._transitions

    def close(self):
        with _lock:
            self._release()
            self.slot = None

    def stage(self, op, key='', data=None, x=0, y=0, z=0, *, values=()):
        with _lock:
            if self.slot is None:
                raise WorkspaceError('Closed workspace session')
            try:
                reply = _lib.pin_step_value(_lib.vm, self.slot, op, key, tuple(values), data, x, y, z)
            except (TypeError, ValueError, OverflowError) as exc:
                raise WorkspaceError(str(exc)) from exc
        if isinstance(reply, dict) and 'error' in reply:
            raise WorkspaceError(reply['error'])
        return reply

    def commit(self):
        with _lock:
            if self.slot is None:
                raise WorkspaceError('Closed workspace session')
            _lib.pin_commit(_lib.vm, self.slot)

    def send(self, *args, **kwargs):
        result = self.stage(*args, **kwargs)
        self.commit()
        return result

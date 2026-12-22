"""Serialize one Eden Foil prompt over its existing standard streams."""
from contextlib import contextmanager, suppress
import os
from pathlib import Path
import re
import secrets
import select
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
from urllib.parse import urlencode

ROOT = Path(__file__).resolve().parents[3]
MAX_REQUEST = 8 * 1024 * 1024
ACTION_MOUNT = "shrine-actions"


def validate_source(source):
    if not isinstance(source, str) or not source.strip() or any(c in source for c in "\x00\r\n"):
        raise ValueError("expected a single nonempty Foil expression or namespace command")
    if len(source.encode()) > MAX_REQUEST:
        raise ValueError("expression too large")


def validate_page(source, page):
    validate_source(source)
    if not re.fullmatch(r':(?:ls|inspect)[ \t]+(?:/[^ \t"]*|"/[^"]*")', source):
        raise ValueError("paging requires :ls or :inspect with an absolute path")
    if type(page) is not int or page < 0:
        raise ValueError("page must be a non-negative integer")


def validate_surface(route, fields):
    if route not in ("/shrine/actions", "/shrine/act"):
        raise ValueError("unknown Goo action route")
    if not isinstance(fields, dict) or not all(isinstance(k, str) and isinstance(v, str)
                                               for k, v in fields.items()):
        raise ValueError("Goo form fields must be a map of strings")


class Prompt:
    """Own the stream boundaries of one Foil evaluator."""

    def __init__(self, proc, port):
        self.proc = proc
        self.port = port
        self.broken = False
        self.lock = threading.Lock()
        self._through(b"> ", 2400)

    def surface(self, route, fields):
        """Send one form to the same HTTP foot that was booted with this prompt."""
        validate_surface(route, fields)
        from http.client import HTTPConnection, HTTPException
        body = urlencode(fields).encode("ascii")
        if len(body) > MAX_REQUEST:
            raise ValueError("Goo form is too large")
        with self.lock:
            if self.proc.poll() is not None:
                raise RuntimeError("the Eden world serving this prompt has stopped")
            # HTTPConnection does not follow redirects or replay a request. The
            # admission response (including stale guard status) belongs to Goo.
            connection = HTTPConnection("127.0.0.1", self.port, timeout=120)
            try:
                connection.request("POST", route, body, {"Content-Type": "application/x-www-form-urlencoded"})
                response = connection.getresponse()
                return response.status, response.read().decode("utf-8")
            except HTTPException as err:
                raise RuntimeError(f"Goo action response failed: {err}") from err
            finally:
                connection.close()

    def _through(self, ending, timeout):
        result = bytearray()
        deadline = time.monotonic() + timeout
        while not result.endswith(ending):
            left = deadline - time.monotonic()
            if left <= 0 or self.proc.poll() is not None:
                self.broken = True
                raise RuntimeError("Eden stopped responding; see its launcher log")
            if not select.select([self.proc.stdout], [], [], min(1.0, left))[0]:
                continue
            chunk = os.read(self.proc.stdout.fileno(), 65536)
            if not chunk:
                self.broken = True
                raise RuntimeError("Eden closed its prompt; see its launcher log")
            result.extend(chunk)
        return result[:-len(ending)].decode()

    def _line(self, source):
        if self.broken:
            raise RuntimeError("Eden lost its prompt")
        # A printed prompt or embedded newline in user output must not end the result.
        marker = str(secrets.randbits(100))
        self.proc.stdin.write(f"{source}\n{marker}\n".encode())
        self.proc.stdin.flush()
        return self._through(f"\n> {marker}\n> ".encode(), 120)

    def evaluate(self, source):
        validate_source(source)
        with self.lock:
            return self._line(source)

    def evaluate_page(self, source, page):
        validate_page(source, page)
        with self.lock:
            result = self._line(source)
            for _ in range(page):
                if result.startswith("error:"):
                    return result
                if not result.endswith("; :more"):
                    raise ValueError("requested page is beyond the end of the listing")
                result = self._line(":more")
            return result


def action_catalog(extras, work):
    """Make the adapter mount available alongside the user's actual mount bags."""
    if (extras / "mounts" / ACTION_MOUNT / "mount.json").is_file():
        return extras
    mount = ROOT / "extras/mounts" / ACTION_MOUNT
    if not (mount / "mount.json").is_file():
        raise RuntimeError(f"missing packaged action mount: {mount}")
    if not (extras / "mounts").is_dir():
        raise ValueError(f"invalid Eden extras directory: {extras}")
    # Bags stay in their real checkouts, including sibling dependencies and
    # host.py-relative assets. Preserve extras/../ paths used by host hooks.
    checkout = Path(work) / "catalog"
    overlay = checkout / extras.name
    mounts = overlay / "mounts"
    mounts.mkdir(parents=True)
    for source, destination, reserved in ((extras.parent, checkout, extras.name),
                                          (extras, overlay, "mounts"),
                                          (extras / "mounts", mounts, ACTION_MOUNT)):
        for entry in source.iterdir():
            if entry.name != reserved and entry != Path(work):
                (destination / entry.name).symlink_to(entry)
    (mounts / ACTION_MOUNT).symlink_to(mount)
    return overlay


@contextmanager
def open_world(eden_root=None, wisp=None, mounts=(), extras=None, peer=None):
    """Launch an isolated transient world and stop its process tree on exit."""
    root = Path(eden_root or os.environ.get("EDEN_ROOT") or ROOT).resolve()
    env = dict(os.environ)
    if wisp := wisp or env.get("WISP"):
        env["WISP"] = os.fspath(wisp)
    with tempfile.TemporaryDirectory(prefix="eden-repl-world-") as work:
        env["TMPDIR"] = work
        if peer:
            # The local-only Foil prompt reads the same grant as a terminal.
            # It has no HTTP foot and cannot serve the private-world action routes.
            env["EDEN_PEER_FILE"] = str(Path(peer).resolve(strict=True))
            port = None
            command = [root / "x/eden-foil", "--repl"]
        else:
            if wisp:
                env["_EDEN_NIX_ROOT"] = str(root)
            with socket.socket() as reservation:
                reservation.bind(("127.0.0.1", 0))
                port = reservation.getsockname()[1]
            catalog = action_catalog(Path(extras).resolve() if extras else root / "extras", work)
            command = [sys.executable, root / "x/eden", "--foil-repl", "--port", str(port), "--extras-root", catalog]
            mounts = [*mounts, ACTION_MOUNT]
        for mount in dict.fromkeys(mounts):
            command.extend(["--mount", mount])
        with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=env,
                              start_new_session=True) as proc:
            try:
                yield Prompt(proc, port)
            finally:
                with suppress(BrokenPipeError):
                    proc.stdin.close()
                try:
                    proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    # x/eden normally handles TERM and cleans its services. Also
                    # signal its own process group when stopped during startup.
                    with suppress(ProcessLookupError):
                        os.killpg(proc.pid, signal.SIGTERM)
                    try:
                        proc.wait(timeout=8)
                    except subprocess.TimeoutExpired:
                        pass
                with suppress(ProcessLookupError):
                    os.killpg(proc.pid, signal.SIGKILL)
                proc.wait()

"""Regression checks for atomic paging and same-world Goo action routing."""
from pathlib import Path
import sys

# This directory also contains the mount's http.py fixture. Keep the standard
# library http package available when this file is executed as a script.
if Path(sys.path[0]).resolve() == Path(__file__).resolve().parent:
    sys.path.pop(0)

from concurrent.futures import ThreadPoolExecutor
from http.server import BaseHTTPRequestHandler, HTTPServer
import tempfile
import threading
import time
import unittest
from unittest.mock import Mock, patch
from urllib.parse import parse_qs

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from repl_runtime import ACTION_MOUNT, Prompt, action_catalog


class Paging(unittest.TestCase):
    def test_requests_keep_their_own_continuation(self):
        # Exercise the real synchronization and continuation logic with a small
        # deterministic stand-in for the state's namespace listing cursor.
        prompt = Prompt.__new__(Prompt)
        prompt.lock = threading.Lock()
        cursor = []
        def line(source):
            if source == ":more":
                return cursor.pop(0)
            cursor[:] = [f"{source} page 1; :more", f"{source} page 2"]
            time.sleep(0.005)
            return f"{source} page 0; :more"
        prompt._line = line
        with ThreadPoolExecutor(max_workers=2) as executor:
            calls = [executor.submit(prompt.evaluate_page, query, 2)
                     for query in (":ls /first", ':inspect "/second member"')]
        self.assertEqual([job.result() for job in calls], [":ls /first page 2", ':inspect "/second member" page 2'])
        with self.assertRaisesRegex(ValueError, "beyond the end"):
            prompt.evaluate_page(":ls /", 3)
        for command, page in ((":ls relative", 0), (":more", 1), (":ls /", -1), (":ls /", True)):
            with self.assertRaises(ValueError):
                prompt.evaluate_page(command, page)


class GooTransport(unittest.TestCase):
    def test_prompt_uses_its_world_once_and_keeps_admission_status(self):
        seen = []
        class Foot(BaseHTTPRequestHandler):
            def do_POST(self):
                form = parse_qs(self.rfile.read(int(self.headers["Content-Length"])).decode(), keep_blank_values=True)
                seen.append((self.path, form))
                status = {"old": 409, "redirect": 307}.get(form.get("expected", [""])[0], 200)
                self.send_response(status)
                if status == 307:
                    self.send_header("Location", "/a-different-action")
                self.end_headers()
                self.wfile.write(b"stale" if status == 409 else b"ok")
            def log_message(self, *_):
                pass
        with HTTPServer(("127.0.0.1", 0), Foot) as foot:
            prompt = Prompt.__new__(Prompt)
            prompt.port = foot.server_port
            prompt.lock = threading.Lock()
            prompt.proc = Mock()
            prompt.proc.poll.return_value = None
            with ThreadPoolExecutor(max_workers=1) as workers:
                task = workers.submit(foot.serve_forever, 0.01)
                try:
                    values = {"target": "/0x11/a", "input:/text": "a+b&c=1\nλ", "empty": ""}
                    self.assertEqual(prompt.surface("/shrine/actions", values), (200, "ok"))
                    self.assertEqual(prompt.surface("/shrine/act", values), (200, "ok"))
                    self.assertEqual(prompt.surface("/shrine/act", {"expected": "old"}), (409, "stale"))
                    self.assertEqual(prompt.surface("/shrine/act", {"expected": "redirect"})[0], 307)
                    with self.assertRaises(ValueError):
                        prompt.surface("https://example.invalid", {})
                    with self.assertRaises(ValueError):
                        prompt.surface("/shrine/act", {"expected": True})
                    self.assertEqual([route for route, _ in seen], ["/shrine/actions", "/shrine/act", "/shrine/act", "/shrine/act"])
                    self.assertEqual(seen[1][1], {k: [v] for k, v in values.items()})
                finally:
                    foot.shutdown()
                    task.result(timeout=2)

    def test_packaged_mount_composes_with_the_selected_catalog(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            package = root / "tool"
            bundled = package / "extras/mounts" / ACTION_MOUNT
            bundled.mkdir(parents=True)
            (bundled / "mount.json").write_text("{}")
            extras = root / "application/extras"
            app = extras / "mounts/app"
            app.mkdir(parents=True)
            (extras / "fixture.txt").write_text("extras")
            (extras.parent / "fixture.txt").write_text("project")
            with patch("repl_runtime.ROOT", package):
                overlay = action_catalog(extras, root / "work")
                self.assertEqual((overlay / "mounts/app").resolve(), app)
                self.assertEqual((overlay / "mounts" / ACTION_MOUNT).resolve(), bundled)
                self.assertEqual((overlay / "fixture.txt").read_text(), "extras")
                self.assertEqual((overlay.parent / "fixture.txt").read_text(), "project")
                self.assertFalse((extras / "mounts" / ACTION_MOUNT).exists())
                (extras / "mounts" / ACTION_MOUNT).symlink_to(bundled)
                self.assertEqual(action_catalog(extras, root / "next"), extras)


if __name__ == "__main__":
    unittest.main()

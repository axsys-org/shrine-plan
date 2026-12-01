"""Smoke checks against the real installed namespace, not fixture HTML."""
import urllib.request
import urllib.error
from pathlib import Path
import runpy


def check(url, node, timeout):
    for path, expected in [('/goo-documentation', 'Goo documentation'),
                           ('/goo-code-reader', 'Code documentation'),
                           ('/goo-documentation?path=/sys', 'data-workspace'),
                           ('/goo-documentation/style.css', '.goo-documentation')]:
        with urllib.request.urlopen(url + path, timeout=timeout) as response:
            assert response.status == 200
            assert expected in response.read().decode()
    for path, method, status in [('/goo-documentation', 'POST', 405),
                                 ('/goo-documentation?path=relative', 'GET', 400),
                                 ('/goo-documentation?path=/sys&path=/app', 'GET', 400),
                                 ('/goo-documentation/missing', 'GET', 404)]:
        request = urllib.request.Request(url + path, method=method)
        try:
            urllib.request.urlopen(request, timeout=timeout)
            raise AssertionError((path, 'Unexpected success'))
        except urllib.error.HTTPError as error:
            assert error.code == status, (path, error.code)


# Explorer owns the workspace schema; Eden only invokes host validation.
def validate(manifest):
    runpy.run_path(str(Path(__file__).resolve().parent.parent /
                       'explorer/workspace_manifest.py'))['validate'](manifest)

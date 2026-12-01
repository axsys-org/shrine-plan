# Explorer owns the workspace schema; Eden only invokes host validation.
from pathlib import Path
import runpy
import urllib.request


def validate(manifest):
    runpy.run_path(str(Path(__file__).resolve().parent.parent /
                       'explorer/workspace_manifest.py'))['validate'](manifest)


def check(url, node, timeout):
    with urllib.request.urlopen(url + '/style-zoo', timeout=timeout) as response:
        assert response.status == 200
        body = response.read().decode()
        assert 'Goo style zoo' in body and 'data-workspace' in body

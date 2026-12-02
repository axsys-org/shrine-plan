# Explorer owns the workspace schema; Eden only invokes host validation.
from pathlib import Path
import runpy
import urllib.request


def validate(manifest):
    runpy.run_path(str(Path(__file__).resolve().parent.parent /
                       'explorer/workspace_manifest.py'))['validate'](manifest)


def check(url, node, timeout):
    for path, expected in [('/torah-study', 'Beit Midrash'),
                           ('/beit-midrash', 'Beit Midrash'),
                           ('/torah-chunks', 'Text library')]:
        with urllib.request.urlopen(url + path, timeout=timeout) as response:
            assert response.status == 200
            assert expected in response.read().decode(), path
    for path, mime in [('/torah-study/style.css', 'text/css'),
                       ('/torah-study/folio.js', 'text/javascript')]:
        with urllib.request.urlopen(url + path, timeout=timeout) as response:
            assert response.status == 200 and response.read(), path
            assert response.headers.get_content_type() == mime, path

import hashlib
import os
import runpy
import subprocess
import tempfile
import sys
import json
import urllib.request
import urllib.parse
from pathlib import Path


def bundle(root, checkout, output):
    subprocess.run([sys.executable, str(root.parent / 'goo/scripts/sync-mash-profile.py'), '--check'], check=True)
    develop = ['nix', '--extra-experimental-features', 'nix-command flakes', 'develop', '--no-update-lock-file',
               '--profile', str(checkout / '.check/explorer-env'), f'path:{root.parent.parent}#debugger', '--command']
    for script in ('build-topoi.mjs', 'build-patch.mjs'):
        subprocess.run(develop + ['node', str(root / script), str(output)], check=True)


def bundle_key(root):
    extras = root.parent.parent
    goo = root.parent / 'goo'
    core = root.parent / 'goo-core'
    inputs = [extras / 'flake.nix', extras / 'flake.lock', root / 'build-topoi.mjs',
              root / 'build-patch.mjs', root / 'patch-preview.mjs',
              goo / 'scripts/sync-mash-profile.py', goo / 'scripts/generate-fonts.py',
              core / 'fonts.foil', core / 'profile.foil', *sorted((goo / 'profile').rglob('*'))]
    digest = hashlib.sha256()
    for path in inputs:
        if path.is_file():
            digest.update(os.fsencode(path.relative_to(extras)) + b'\0')
            if path.is_symlink():
                digest.update(os.fsencode(path.resolve()) + b'\0')
            digest.update(hashlib.sha256(path.read_bytes()).digest())
    # A copy with identical bytes would still break the browser profile contract.
    runpy.run_path(str(goo / 'scripts/sync-mash-profile.py'))['check_browser_profile_links']()
    return digest.hexdigest()


def prepare(root, work, check, cleanup, context):
    # Eden reads the actual folder. Verify the outputs as well as the inputs
    # so deleted assets or a local Mash build cannot masquerade as a hit.
    checkout = root.parents[2]
    stamp = checkout / '.check/explorer-assets.json'
    stamp.parent.mkdir(exist_ok=True)
    local = os.environ.get('GOO_PATCH_MASH_ROOT')
    names = ('goo-topoi-components.js', 'goo-topoi-components.css', 'goo-patch-components.js')
    def outputs(folder):
        return [hashlib.sha256((folder / name).read_bytes()).hexdigest() for name in names]
    key = bundle_key(root)
    if not local and stamp.is_file() and all((root / n).is_file() for n in names):
        if stamp.read_text() == json.dumps([key, outputs(root)]):
            return root, []
    with tempfile.TemporaryDirectory(dir=stamp.parent) as temp:
        built = Path(temp)
        bundle(root, checkout, built)
        if bundle_key(root) != key:
            raise ValueError('Explorer inputs changed during bundling. Retry startup.')
        receipt = built / 'receipt'
        receipt.write_text(json.dumps([key, outputs(built)]))
        for name in names:
            (built / name).replace(root / name)
        if not local:
            receipt.replace(stamp)
    return root, []


def check(url, node, timeout):
    for path, expected in [('/views', 'Namespace'), ('/views/' + node + '/hello', '/sys/slot/synthetic'), ('/ns', 'sh-triptych'), ('/ns/' + node + '/hello', 'Hello from Eden.')]:
        with urllib.request.urlopen(url + path, timeout=timeout) as response:
            assert expected in response.read().decode()
    for path in ('/ns/sys/mold', '/ns/sys/types/mop/node'):
        with urllib.request.urlopen(url + path, timeout=timeout) as response:
            assert 'no record at this node' not in response.read().decode(), path
    # Runtime definitions belong to /sys in a shared-library world and to the
    # local node in a world prepared for live core replacement.
    runtime_target = None
    for owner in ('sys', node):
        path = '/ns/' + owner + '/lib/stdlib/runtime/eden/boot'
        with urllib.request.urlopen(url + path, timeout=timeout) as response:
            if 'no record at this node' not in response.read().decode():
                runtime_target = path.removeprefix('/ns')
    assert runtime_target, 'runtime bootstrap definition is missing'
    fields = dict(target=runtime_target, slot='/sys/slot/documentation',
                  width='800', textScale='1', direction='ltr')
    request = urllib.request.Request(url + '/goo/render',
                                     data=urllib.parse.urlencode(fields).encode())
    with urllib.request.urlopen(request, timeout=timeout) as response:
        article = json.load(response)['html']
        assert 'doc-source' in article and 'Normalized definition read' in article, \
            'Explorer did not install the compiler documentation adapter'
    with urllib.request.urlopen(url + '/style.css', timeout=timeout) as response:
        assert response.read()
    for path, mime in [('/static/goo-profile.css', 'text/css'),
                       ('/static/goo-profile.json', 'application/json'),
                       ('/static/goo-topoi-components.js', 'text/javascript'),
                       ('/static/goo-topoi-components.css', 'text/css'),
                       ('/static/goo-topoi.js', 'text/javascript'),
                       ('/static/goo-Sans400.ttf', 'font/ttf')]:
        with urllib.request.urlopen(url + path, timeout=timeout) as response:
            actual = response.headers.get_content_type()
            assert actual == mime or (mime == "text/javascript" and actual == "application/javascript")
            body = response.read()
            assert body
            if path in ('/static/goo-profile.css', '/static/goo-profile.json'):
                assert body == (Path(__file__).parent / path.rsplit('/', 1)[1]).read_bytes()
            if mime == 'font/ttf':
                assert body == (Path(__file__).parent / "goo-Sans400.ttf").read_bytes()
    with urllib.request.urlopen(url + '/live', timeout=timeout) as response:
        assert response.headers.get_content_type() == 'text/html'
        live_html = response.read().decode()
        assert 'id="live"' in live_html
    # the page names each asset with a hash of the file it was stamped from; the served file must hash the same,
    # or a browser that cached the old viewer keeps it (run version-assets.py after a change)
    import hashlib, re
    for name in ('goo-live.css', 'goo-live.js'):
        stamped = re.search(r'/static/%s\?v=([0-9a-f]+)' % re.escape(name), live_html)
        assert stamped, name + ' is not versioned in /live'
        # fetch exactly what the page asks for, query and all: a static route that ignores the query serves a 404 here
        with urllib.request.urlopen(url + stamped.group(0), timeout=timeout) as response:
            assert hashlib.sha256(response.read()).hexdigest()[:10] == stamped.group(1), name + ' served does not match its stamp'
    for path, mime in [('/static/goo-live.html', 'text/html'),
                       ('/static/goo-live.css', 'text/css'),
                       ('/static/goo-live.js', 'text/javascript')]:
        with urllib.request.urlopen(url + path, timeout=timeout) as response:
            actual = response.headers.get_content_type()
            assert actual == mime or (mime == "text/javascript" and actual == "application/javascript")
            assert response.read() == (Path(__file__).parent / path.rsplit('/', 1)[1]).read_bytes()

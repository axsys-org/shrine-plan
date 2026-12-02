import subprocess
import sys
import json
import urllib.request
import urllib.parse
from pathlib import Path


def prepare(root, work, check, cleanup, context):
    root = root.resolve()
    subprocess.run([sys.executable, str(root.parent / 'goo/scripts/sync-mash-profile.py'), '--check'], check=True)
    bag = work / 'bag'
    bag.mkdir(parents=True)
    for source in root.iterdir():
        if source.is_file():
            (bag / source.name).symlink_to(source)
    # --profile keeps a garbage-collector root for the node toolchain and the workspace in the checkout, so a
    # nix-collect-garbage between boots does not turn a seconds-long resume into a rebuild of the bundle
    checkout = root.parent.parent.parent
    (checkout / '.check').mkdir(exist_ok=True)
    develop = ['nix', '--extra-experimental-features', 'nix-command flakes', 'develop', '--no-update-lock-file',
               '--profile', str(checkout / '.check/explorer-env'), f'path:{root.parent.parent}#debugger', '--command']
    subprocess.run(develop + ['node', str(root / 'build-topoi.mjs'), str(bag)], check=True)
    subprocess.run(develop + ['node', str(root / 'build-patch.mjs'), str(bag)], check=True)
    return bag, []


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

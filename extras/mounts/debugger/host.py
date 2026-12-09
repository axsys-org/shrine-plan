"""Checks of the debugger mount against a running world. extras/x/bundles builds its assets."""
import hashlib
import json
from pathlib import Path
import urllib.request
import urllib.error


def check(url, node, timeout):
    def checkpoint():
        key = 'v1/x:' + node[2:] + '/ts:696f/ts:68747470'
        with urllib.request.urlopen(url + '/debug-read/physical?pathKey=' + key + '&collection=children&limit=1', timeout=timeout) as response:
            value = json.load(response)
            return value['epoch'], value['total']
    built = json.loads((Path(__file__).resolve().parent / 'build.json').read_text())['assets']
    before = checkpoint()
    with urllib.request.urlopen(url + '/debug/' + node + '/app/debug', timeout=timeout) as response:
        assert 'data-grove-contract="debugger/v1"' in response.read().decode()
    for asset, source in [('debug.js', 'debug.js'), ('debug.css', 'debug.css'),
                          ('debug-mash.js', 'mash.js'), ('debug-components.css', 'components.css')]:
        with urllib.request.urlopen(url + '/' + asset, timeout=timeout) as response:
            assert response.status == 200
            assert hashlib.sha256(response.read()).hexdigest() == built[source]
    for path in ('/debug/' + node, '/debug/' + node + '/log?limit=2',
                 *('/debug/' + node + '?scope=' + scope
                   for scope in ('workspace', 'outline', 'preview'))):
        with urllib.request.urlopen(url + path, timeout=timeout) as response:
            assert response.headers['Content-Type'] == 'text/html; charset=utf-8'
            assert 'data-grove-contract="debugger/v1"' in response.read().decode()
    for path in ('/debug/' + node + '/log?limit=41',
                 '/debug-read/value?bad=1', '/debug-read/physical?bad=1'):
        try:
            urllib.request.urlopen(url + path, timeout=timeout)
        except urllib.error.HTTPError as error:
            assert error.code == 400, (path, error.code)
        else:
            raise AssertionError('Malformed read accepted: ' + path)
    assert checkpoint() == before, 'Inspection must not append journal events or HTTP records'

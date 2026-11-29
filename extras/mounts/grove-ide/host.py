import urllib.request

def check(url, node, timeout):
    for path, expected in [('/grove-ide', 'Grove IDE'),
                           ('/static/goo-workspace.js', 'class GooWorkspace'),
                           ('/grove-ide?path=/' + node + '/app/debug', 'data-goo-node')]:
        with urllib.request.urlopen(url + path, timeout=timeout) as response:
            assert expected in response.read().decode()
    request = urllib.request.Request(url + '/grove-ide', data=b'', method='POST')
    try:
        urllib.request.urlopen(request, timeout=timeout)
        raise AssertionError('Inspector accepted a write')
    except urllib.error.HTTPError as error:
        assert error.code == 405

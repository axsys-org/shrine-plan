"""The MCP mount is local only: it listens with the world on 127.0.0.1 and has no credential."""
import json
from pathlib import Path
import sys
import urllib.request


def prepare(root, work, check, cleanup, context):
    if not check:
        print('MCP at /mcp of the world\'s URL (local, no credential); the live page at /live?views=/0x11/user/<folder>; setup in extras/mounts/mcp/SETUP.md', flush=True)
    return root, []


def ready(url, context):
    """Write /agent/launcher/world so an agent can tell a kept world from a temporary one."""
    record = {'path': '/agent/launcher/world',
              'slots': {'kept': context['kept'], 'directory': context['world'], 'mounts': ' '.join(context['mounts'])}}
    body = json.dumps({'jsonrpc': '2.0', 'id': 1, 'method': 'tools/call',
                       'params': {'name': 'mcp/write', 'arguments': {'records': [record], 'who': 'launcher'}}}).encode()
    request = urllib.request.Request(url + '/mcp', body, {'Content-Type': 'application/json'})
    try:
        with urllib.request.urlopen(request, timeout=context['request_timeout']) as response:
            reply = json.load(response)
        if 'error' in reply or reply.get('result', {}).get('isError'):
            print(f'The world record was refused: {reply}', file=sys.stderr, flush=True)
    except (OSError, ValueError) as error:
        print(f'The world record was not written: {error}', file=sys.stderr, flush=True)


def check(base, node, timeout):
    import runpy
    runpy.run_path(str(Path(__file__).parent / 'tests' / 'http.py'))['check'](base, node, timeout)

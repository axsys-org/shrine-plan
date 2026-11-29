#!/usr/bin/env python3
"""Serve the Precinct command surface and proxy its MCP calls to the local Shrine world."""
import json
import mimetypes
import os
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.parse import urlsplit
from urllib.request import Request, urlopen

ROOT = Path(__file__).resolve().parent
WEB = ROOT / 'web'
WORLD = os.environ.get('PRECINCT_WORLD', 'http://127.0.0.1:8150').rstrip('/')
PORT = int(os.environ.get('PRECINCT_UI_PORT', '8151'))
THREE_CDN = 'https://cdn.jsdelivr.net/npm/three@0.160.0/'
THREE_LOCAL = Path(os.environ.get('PRECINCT_THREE', WEB / 'vendor/three'))   # an unpacked three@0.160 package, optional


class Handler(BaseHTTPRequestHandler):
    def respond(self, status, body, content_type, **headers):
        self.send_response(status)
        self.send_header('Content-Type', content_type)
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Cache-Control', 'no-store')
        for name, value in headers.items():
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path = urlsplit(self.path).path
        if path == '/config.json':
            return self.respond(200, json.dumps({'world': WORLD}).encode(), 'application/json')
        if path.startswith('/vendor/three/'):          # a local copy when there is one, the pinned CDN build otherwise
            rest = path[len('/vendor/three/'):]
            local = (THREE_LOCAL / rest).resolve()
            if local.is_file() and THREE_LOCAL.resolve() in local.parents:
                return self.respond(200, local.read_bytes(), 'text/javascript')
            return self.respond(302, b'', 'text/plain', Location=THREE_CDN + rest)
        base, rest = (ROOT / 'data', path[len('/data/'):]) if path.startswith('/data/') else (WEB, path.lstrip('/') or 'index.html')
        file = (base / rest).resolve()
        if base.resolve() not in file.parents or not file.is_file():
            return self.respond(404, b'Not found', 'text/plain')
        kind = mimetypes.guess_type(str(file))[0] or 'application/octet-stream'
        if file.suffix == '.js':
            kind = 'text/javascript'
        self.respond(200, file.read_bytes(), kind)

    def do_POST(self):
        if urlsplit(self.path).path != '/mcp':
            return self.respond(404, b'Not found', 'text/plain')
        body = self.rfile.read(int(self.headers.get('Content-Length', 0)))
        try:
            with urlopen(Request(WORLD + '/mcp', body, {'Content-Type': 'application/json'}), timeout=180) as reply:
                self.respond(reply.status, reply.read(), reply.headers.get('Content-Type', 'application/json'))
        except HTTPError as error:
            self.respond(error.code, error.read(), 'application/json')
        except (URLError, OSError) as error:
            self.respond(503, json.dumps({'error': {'message': f'world unreachable: {error}'}}).encode(), 'application/json')

    def log_message(self, *args):
        pass


if __name__ == '__main__':
    print(f'Precinct: http://127.0.0.1:{PORT}  (world {WORLD})', flush=True)
    ThreadingHTTPServer(('127.0.0.1', PORT), Handler).serve_forever()

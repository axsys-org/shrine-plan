"""Descriptor validation for mounts using Explorer's declarative workspace hooks."""
import re


def validate(data):
    name = data['name']
    def reject(message):
        raise ValueError(f'{name}: workspace {message}')
    def fields(value, allowed, required):
        if not isinstance(value, dict) or set(value) - set(allowed) or set(required) - set(value):
            reject('has unknown or missing fields')
    def path(value, empty=False):
        if (not isinstance(value, list) or (not value and not empty) or
                any(not isinstance(x, str) or not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_-]*', x) for x in value)):
            reject('paths must be arrays of namespace names')
    items = data.get('workspaces', [])
    if not isinstance(items, list):
        reject('registrations must be an array')
    names, entries = set(), set()
    for item in items:
        fields(item, ('name', 'route', 'entry', 'receiver', 'shell', 'panes'), ('name', 'route', 'entry', 'receiver'))
        key = item['name']
        if not isinstance(key, str) or not re.fullmatch(r'[a-z][a-z0-9_-]*', key) or key in names:
            reject('name must be unique and canonical')
        names.add(key)
        route = item['route']
        if not isinstance(route, str) or not re.fullmatch(r'/[A-Za-z0-9_-]+(?:/[A-Za-z0-9_-]+)*', route):
            reject('route must be canonical and non-root')
        path(item['entry'])
        entry = tuple(item['entry'])
        if entry in entries:
            reject('entry pane cannot have two hosted receivers')
        entries.add(entry)
        receiver = item['receiver']
        fields(receiver, ('slot', 'initial', 'admission', 'routeRoots'), ('slot', 'initial'))
        path(receiver['slot']); path(receiver['initial'], empty=True)
        if 'routeRoots' in receiver:
            roots = receiver['routeRoots']
            if not isinstance(roots, list) or not roots:
                reject('routeRoots must list namespace prefixes')
            for root in roots:
                path(root)
            if not any(receiver['initial'][:len(root)] == root for root in roots):
                reject('initial must be within routeRoots')
        if receiver.get('admission', 'namespace') not in ('namespace', 'record'):
            reject('admission must be namespace or record')
        for loc in (item['entry'], receiver['slot']):
            if not any(loc[:len(u['root'])] == u['root'] for u in data.get('grove', [])):
                reject('entry and receiver slot must belong to this mount’s Grove roots')
        panes = item.get('panes', [])
        if not isinstance(panes, list):
            reject('panes must be an array of declarations')
        for pane in panes:
            path(pane)
            if tuple(pane) in entries or not any(pane[:len(u['root'])] == u['root'] for u in data.get('grove', [])):
                reject('route pane must be unique and belong to this mount')
            entries.add(tuple(pane))
        shell = item.get('shell', {})
        fields(shell, ('title', 'brand', 'subtitle', 'stylesheet', 'breadcrumbs', 'navigation', 'footer'), ())
        for key in ('title', 'brand', 'subtitle', 'stylesheet', 'footer'):
            if key in shell and not isinstance(shell[key], str):
                reject(f'shell {key} must be text')
        if 'breadcrumbs' in shell and not isinstance(shell['breadcrumbs'], bool):
            reject('breadcrumbs must be boolean')
        if shell.get('stylesheet') and shell['stylesheet'] not in data.get('assets', {}):
            reject('stylesheet must name a declared asset')
        if not isinstance(shell.get('navigation', []), list):
            reject('navigation must be an array')
        for link in shell.get('navigation', []):
            if not isinstance(link, list) or len(link) != 2 or not isinstance(link[0], str):
                reject('navigation entries must contain a label and path')
            path(link[1], empty=True)
    pages = [item['route'] for item in items]
    claims = pages + list(data.get('assets', {}))
    if len(claims) != len(set(claims)):
        reject('page and asset routes must be distinct')
    if not set(claims).issubset(data.get('routes', [])):
        reject('page and asset routes must be declared in routes')

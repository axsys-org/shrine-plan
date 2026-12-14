"""Consume a hosted Goo pane and its published render/action contracts."""
from dataclasses import dataclass, field
from html.parser import HTMLParser
import json
import math
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.parse import urlencode, urlsplit
from urllib.request import Request, urlopen
from uuid import uuid4


class WorkspaceError(ValueError):
    """A rejected interaction or an unsupported published presentation."""


def check(condition, message):
    if not condition:
        raise WorkspaceError(message)


def identity(*parts):
    return json.dumps(parts, ensure_ascii=False, separators=(',', ':'))


class Entry(HTMLParser):
    """The ordinary workspace page names its receiver, declaration and view."""
    def __init__(self):
        super().__init__()
        self.hosts = []

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if 'goo-session' in (attrs.get('class') or '').split() and 'data-workspace' in attrs:
            self.hosts.append(tuple(attrs.get('data-' + k) for k in ('target', 'view', 'workspace')))


def preparation_width(width):
    # Explorer prepares the largest supported pane layout that fits the host.
    return next((w for w in (720, 480, 240) if w <= width), width)


def observation(snap):
    # Projection sequence and covered receipts may change because another
    # object changed. Only the subject and its action guards own this draft.
    return tuple(snap[k] for k in ('subject', 'target', 'life', 'expected', 'displayed', 'publication'))


def checked_bindings(bundle):
    nodes = {n['id']: n for n in bundle['display']['nodes']}
    check(len(nodes) == len(bundle['display']['nodes']), 'Duplicate prepared node')
    bindings, seeds, slots = {}, {}, set()
    for c in bundle['controls']:
        b = c['binding']
        node_id = b['nodeId']
        kind = 'input' if c['kind'] == 'input' else (
            ('invoke-and-become' if c['become'] else 'invoke') if c['invoke'] else
            ('become' if c['become'] else 'none'))
        check(c['kind'] in ('input', 'action') and b['version'] == 1 and b['kind'] == kind
              and node_id == c['id'] and b['route'] == c['control'] and b['slot'] == c['slot']
              and b['captures'] == c['captures'] and b['presented'] == (node_id in nodes),
              'Invalid prepared binding')
        check(node_id not in bindings, 'Duplicate control')
        bindings[node_id] = b
        if not b['presented']:
            continue
        n = nodes[node_id]
        check(n['kind'] == ('input' if kind == 'input' else 'button'), 'Invalid bound node kind')
        if kind == 'input':
            slot = b['slot']
            check(slot and slot not in slots, 'Ambiguous input slot')
            check('editing' not in n, 'Structured input needs a rich-text editor')
            slots.add(slot)
            seeds[node_id] = n['semantics']['value']
    check(all(n['kind'] != 'input' or n['id'] in seeds for n in nodes.values()),
          'Input has no presented binding')
    return {k: b for k, b in bindings.items() if b['presented']}, seeds


def slider_number(value, maximum):
    check(isinstance(value, str) and (not value or (value.isascii() and value.isdecimal())),
          'Slider requires a decimal string or an inherited value')
    digits = value.lstrip('0') or '0'
    check(len(digits) <= 5 and int(digits) <= maximum, 'Slider value exceeds its maximum')
    return int(digits)


def slider_limit(semantics):
    bounds = semantics['range']
    maximum = bounds['maximum']
    check(type(bounds['minimum']) in (int, float) and bounds['minimum'] == 0
          and type(maximum) in (int, float) and 1 <= maximum <= 65535 and int(maximum) == maximum,
          'Invalid prepared slider range')
    check(type(bounds['value']) in (int, float)
          and slider_number(semantics['value'], maximum) == bounds['value'],
          'Prepared slider seed and range disagree')
    return int(maximum)


@dataclass
class Surface:
    place: str
    selector: str | None
    follower: bool
    bundle: dict
    bindings: dict
    seeds: dict
    slider_limits: dict = field(default_factory=dict)
    boolean_fields: set = field(default_factory=set)
    guard: str = field(init=False)

    def __post_init__(self):
        # A prepared surface and its snapshot are immutable until the next layout.
        self.guard = identity(*observation(self.bundle['snapshot']))


class Workspace:
    def __init__(self, url):
        parts = urlsplit(url)
        check(parts.scheme in ('http', 'https') and parts.netloc, 'Expected a hosted workspace URL')
        self.base = f'{parts.scheme}://{parts.netloc}'
        from local_recipe import RecipeRegistry
        self._recipe_registry = RecipeRegistry()
        self.virtual = None
        self._pane_instances = {}
        self.measure_pages = False
        virtual = None
        # The entry page is used only for bootstrapping the hosted receiver.
        # All view content, membership and operations come from structured responses.
        with urlopen(url, timeout=60) as response:
            body = response.read()
            if response.headers.get_content_type() == 'application/json':
                entry = json.loads(body)
                check(entry['version'] == 1, 'Unsupported workspace entry')
                if entry.get('kind') == 'fixed-pitch-pane':
                    virtual = entry
                else:
                    self.target, self.view, self.workspace = entry['target'], entry['view'], entry['view']
            else:
                entry = Entry()
                entry.feed(body.decode('utf-8'))
                check(len(entry.hosts) == 1 and all(entry.hosts[0]), 'Expected one hosted Goo workspace')
                self.target, self.view, self.workspace = entry.hosts[0]
        profile_file = Path(__file__).resolve().parents[2] / 'explorer/goo-profile.json'
        profile = json.loads(profile_file.read_text())
        self.profile = {k: profile[k] for k in ('id', 'revision', 'version')}
        if virtual is not None:
            from virtual_pane import FixedPitchPane
            self.virtual = FixedPitchPane(virtual, self._request, self.profile, registry=self._recipe_registry)
        self._renders = {}
        self._sources = {}
        self._choices = {}
        self._recipes = {}
        self._draft_owners = []
        self._surfaces = {}
        self._members = {}
        from foil_session import Session
        self._session = Session()
        self._locked = False
        self.last_action = None

    def close(self):
        self._session.close()
        for pane in self._pane_instances.values():
            pane.session.close()
        if self.virtual:
            self.virtual.session.close()
        self._recipe_registry.close()

    def _request(self, path, fields, post=False):
        data = urlencode(fields).encode('ascii')
        url = self.base + path
        if not post:
            url += '?' + data.decode('ascii')
        req = Request(url, data=data if post else None, headers={'Accept': 'application/json'})
        with urlopen(req, timeout=90) as response:
            return json.load(response)

    def _render(self, target, width, scale, **selector):
        context = dict(width=preparation_width(width), textScale=scale, direction='ltr')
        key = (target, tuple(context.values()), tuple(sorted(selector.items())))
        if key not in self._renders:
            data = self._request('/goo/render', dict(target=target, **context, **selector), post=True)
            check(data['ok'] and data['version'] == 1 and data['context'] == context,
                  'Unexpected Goo render response')
            check(all(data['profile'].get(k) == v for k, v in self.profile.items()), 'Goo profile mismatch')
            snap = data['snapshot']
            check(snap['subject'] == target and all(snap.get(k) for k in
                  ('target', 'expected', 'life', 'displayed', 'publication')), 'Unexpected render snapshot')
            check(not selector.get('view') or selector['view'] == data['view'], 'Unexpected rendered view')
            check(not selector.get('slot') or selector['slot'] == data['slot'], 'Unexpected rendered slot')
            self._renders[key] = data
        return self._renders[key]

    def _source(self, node):
        key = (node['source'], node['topology'], node['axis'] or 'z')
        if key not in self._sources:
            source = self._request('/goo/source', dict(zip(('target', 'topology', 'axis'), key)))
            check(source['id'] == key[0] and source['axis'] == key[2] and source['life']
                  and source['topology'] == (key[1] or 'children'),
                  'Unexpected Goo source')
            check(source['bounded'], 'Finite source exceeds the Goo membership limit')
            seen = set()
            for m in source['members']:
                check(m['source'] == source['id'] and m['sourceLife'] == source['life']
                      and m['axis'] == source['axis'] and m['type'] == source['type']
                      and m['key'] not in seen, 'Invalid Goo membership')
                seen.add(m['key'])
            self._sources[key] = source
        return self._sources[key]

    def layout(self, width, text_scale=1):
        check(math.isfinite(width) and 1 <= width <= 100000
              and math.isfinite(text_scale) and 0 < text_scale <= 10, 'Invalid viewport')
        width = int(width)
        if self.virtual:
            return dict(kind='virtual-source', source=self.virtual)
        root = self._render(self.target, width, text_scale, view=self.view, workspace=self.workspace)
        check(root['kind'] == 'pane', 'Expected a hosted pane')
        surfaces, members, pane_instances = {}, {}, {}

        def column(children):
            return {'kind': 'column', 'children': children}

        def surface(place, sid, target, size, expected_life, follower=False, token=None,
                    selected=False, **selector):
            data = self._render(target, size, text_scale, **selector)
            snap = data['snapshot']
            check(snap['life'] == expected_life, 'Displayed subject was removed or replaced')
            check('display' in data and data['display']['context'] == data['context']
                  and all(data['display']['profile'].get(k) == v for k, v in self.profile.items()),
                  'Missing or mismatched prepared display')
            owner = identity(place, target, snap['life'], data['view'],
                             snap.get('recipePublication', snap['publication']))
            bindings, seeds = checked_bindings(data)
            limits = {n['id']: slider_limit(n['semantics']) for n in data['display']['nodes']
                      if n['kind'] == 'input' and n['semantics']['role'] == 'slider'}
            boolean_fields = {n['id'] for n in data['display']['nodes']
                              if n['kind'] == 'input' and n['semantics']['role'] in ('checkbox', 'switch')}
            surfaces[owner] = Surface(place, sid, follower, data, bindings, seeds, limits, boolean_fields)
            return dict(kind='surface', owner=owner, bundle=data, member=token, selected=selected)

        def visit(node, size, path, scopes):
            kind = node['kind']
            if kind == 'fixed-pitch-pane':
                # The same published source may appear in both halves of a split.
                # Its record keys alone cannot distinguish the two draft owners.
                from virtual_pane import FixedPitchPane
                from local_recipe import published_recipe
                snap = root['snapshot']
                occurrence = identity(self.target, self.view, snap['life'], snap['publication'], path)
                instance = (occurrence, node['id'], node['revision'], published_recipe(node))
                check(instance not in pane_instances, 'Duplicate virtual pane occurrence')
                pane = self._pane_instances.get(instance)
                if pane is None:
                    pane = FixedPitchPane(node, self._request, self.profile, occurrence, self._recipe_registry)
                pane_instances[instance] = pane
                return dict(kind='virtual-source', source=pane)
            if kind == 'selection':
                source = self._source(node)
                sid = identity(path, source['id'], source['life'], source['axis'])
                choices = []
                for m in source['members']:
                    if m['status'] != 'available':
                        continue
                    token = identity(sid, m['key'], m['life'], m['subject'])
                    choices.append((token, m))
                    members[token] = (sid, m)
                if sid not in self._choices:
                    initial = next((token for token, m in choices if m['key'] == node.get('initial')), None)
                    self._step('initial', sid, initial)
                scopes = {**scopes, node['key']: (sid, choices)}
            if kind in ('selection', 'pane', 'split'):
                items = node.get('children', [])
                columns = min(len(items), max(1, (size + 12) // 332)) if kind == 'split' and items else 1
                gap = 12
                extent, remainder = divmod(size - (columns - 1) * gap, columns)
                sizes = [extent + (i % columns < remainder) for i in range(len(items))]
                children = [visit(child, w, path + ((child['kind'], child.get('key') or i),), scopes)
                            for i, (child, w) in enumerate(zip(items, sizes))]
                if kind == 'split':
                    return dict(kind='split', columns=columns, gap=gap, childWidths=sizes, children=children)
                return column(children)
            if kind == 'native':
                leaf = surface(identity(path), None, self.target, size, root['snapshot']['life'],
                               workspace=self.workspace, view=self.view, node=node['node'])
                check(observation(root['snapshot']) == observation(leaf['bundle']['snapshot']),
                      'Parent pane changed while preparing a native surface')
                return leaf
            check(kind in ('list', 'topos', 'follow'), f'Unsupported pane node {kind!r}')
            check(node['selection'] in scopes, 'Unbound pane selection')
            sid, choices = scopes[node['selection']]
            accepted = self._choices[sid]
            if kind in ('list', 'topos'):
                check(node.get('renderer') in ('', 'list'), 'Unsupported topos renderer')
                return column([surface(identity(path, token), sid, m['subject'], size, m['life'],
                                       token=token, selected=token == accepted, slot=node['slot'])
                               for token, m in choices])
            if accepted is None:
                return dict(kind='status', text='Choose a member.')
            if accepted not in members:
                return dict(kind='status', text='Selected member is unavailable.')
            m = members[accepted][1]
            place = identity(path, accepted)
            return surface(place, sid, m['subject'], size, m['life'], follower=True,
                           slot=self._recipes.get(place, node['slot']))

        tree = column([visit(n, width, ((n['kind'], n.get('key') or i),), {})
                       for i, n in enumerate(root['description'])])
        if self._draft_owners:
            self._session.send('validate', data={owner: surfaces[owner].guard
                                                 for owner in self._draft_owners if owner in surfaces})
        self._surfaces, self._members = surfaces, members
        for old in self._pane_instances.keys() - pane_instances.keys():
            self._pane_instances[old].retire()
        self._pane_instances = pane_instances
        self._recipe_registry.retain(pane.publication for pane in pane_instances.values() if pane.provider)
        return tree

    def _step(self, op, key='', data=None, status=0, *, values=()):
        # Keep only the view that prepared surfaces consume. The PLAN session
        # owns selection, recipes, drafts, guards and any outstanding command.
        self._choices, self._recipes, self._draft_owners, form, invalidate = self._session.send(op, key, data, status, values=values)
        self._locked = form is not None
        if invalidate:
            self._surfaces.clear()
        return form

    def select(self, member):
        check(member in self._members, 'Stale row selection')
        sid, _ = self._members[member]
        retiring = [dict(owner=owner, place=s.place) for owner, s in self._surfaces.items()
                    if s.follower and s.selector == sid]
        self._step('select', sid, dict(member=member, retiring=retiring))

    def inputs(self, owner):
        values = self._surfaces[owner].seeds.copy()
        if owner in self._draft_owners:
            for fields in self._session.send('fields', owner):
                values.update(fields)
        return values

    def _bound(self, owner, node_id):
        check(owner in self._surfaces, 'Stale presentation')
        s = self._surfaces[owner]
        check(node_id in s.bindings, 'The requested control is not presented')
        return s, s.bindings[node_id]

    def input(self, owner, node_id, value):
        self.update_inputs([(owner, node_id, value)])

    @property
    def inputs_locked(self):
        return self._locked or (self.virtual is not None and self.virtual.retired)

    def update_inputs(self, updates):
        batch = []
        for owner, node_id, value in updates:
            s, binding = self._bound(owner, node_id)
            check(binding['kind'] == 'input', 'Expected a bound input')
            batch.extend((owner, node_id, value, s.seeds[node_id], str(s.slider_limits.get(node_id, 0)),
                          '1' if node_id in s.boolean_fields else '0', s.guard))
        self._step('edit', values=batch)

    def activate(self, owner, node_id):
        s, b = self._bound(owner, node_id)
        form = self._step('activate', owner, dict(
            id=node_id, kind=b['kind'], place=s.place, slot=b['slot'], follower=s.follower,
            route=b['route'], captures=bool(b['captures']), view=s.bundle['view'],
            snapshot=s.bundle['snapshot'], invocation=str(uuid4()),
            inputs=[dict(id=k, seed=v, slot=s.bindings[k]['slot']) for k, v in s.seeds.items()]))
        if form is None:
            return None
        try:
            receipt = self._request('/goo/act', form, post=True)
        except HTTPError as err:
            detail = err.read().decode(errors='replace')
            self._step('receipt', status=err.code)
            self.last_action = dict(form=form, status=err.code, receipt=detail)
            raise WorkspaceError(f'Goo rejected the action ({err.code}): {detail}') from err
        except (OSError, URLError, ValueError):
            # No reliable status. The reducer retains the exact pending form.
            self._step('receipt', status=0)
            raise
        self._step('receipt', data=receipt, status=200)
        self.last_action = dict(form=form, status=200, receipt=receipt)
        self._renders.clear()
        self._sources.clear()
        return self.last_action

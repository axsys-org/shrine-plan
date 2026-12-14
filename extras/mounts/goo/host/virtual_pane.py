"""Consume immutable, rank-addressable pages of normal prepared Goo rows."""
from foil_session import Session
from hashlib import sha256
from time import monotonic_ns
from urllib.parse import urlsplit

from local_recipe import published_recipe
from prepared_workspace import WorkspaceError, check, identity


def unsigned(value):
    return type(value) is int and 0 <= value <= 0x7fffffff


class FixedPitchPane:
    def __init__(self, description, request, profile, occurrence=None, registry=None):
        self.count, self.pitch, self.height, self.overscan = (
            description[k] for k in ('count', 'pitch', 'height', 'overscan'))
        self.offset = description.get('initialOffset', 0)
        check(all(unsigned(n) for n in (self.count, self.pitch, self.height, self.overscan, self.offset))
              and self.pitch and self.height and self.count * self.pitch <= 0x7fffffff,
              'Invalid published virtual pane geometry')
        self.revision = description['revision']
        check(all(isinstance(s, str) and s for s in (description['id'], self.revision)),
              'A virtual pane requires an immutable source revision')
        self.publication = published_recipe(description)
        self.provider = registry.resolve(self.publication) if registry else None
        # This identity travels with every mounted editor. Hash its complete
        # ownership tuple once, including the occurrence of a nested pane.
        owner = identity('fixed-pitch-pane', occurrence, description['id'], self.revision, self.publication)
        self.id = 'vp/' + sha256(owner.encode()).hexdigest()
        self.path, self.params = description['page'], description.get('params', {})
        route = urlsplit(self.path)
        check(not any((route.scheme, route.netloc, route.query, route.fragment)) and self.path.startswith('/')
              and not self.path.startswith('//') and isinstance(self.params, dict)
              and all(isinstance(k, str) and isinstance(v, str) for k, v in self.params.items())
              and not self.params.keys() & {'width', 'height', 'offset'}, 'Invalid virtual page route')
        self.request, self.profile = request, profile
        self.session = Session()
        self.session.send('pane', data=self.height, x=self.count, y=self.pitch, z=self.overscan)
        self.pages = {}
        self.placements = {}
        self.input_template = None
        self.shapes = {}
        self.drafts = {}
        self.retired = False
        self.parked = None
        self._limit, self._lf, self._cr, self._focus, self._change = self.session.transitions()
        self.visible_inputs = {}
        self.measuring = False
        self.last_metrics = None

    def retire(self):
        if self.retired:
            return
        self.session.send('retire')
        self.retired = True
        self.placements.clear()
        self.input_template = None
        self.drafts.clear()
        self.pages.clear()
        self.shapes.clear()
        self.visible_inputs.clear()
        self.parked = None

    def page(self, width, available_height, offset):
        # Foil chooses a physical cache slot and clamps the request using the
        # publisher's viewport routine. Failed fetches never advance recency.
        height, offset, first, end, maximum, slot, hit = self.session.stage(
            'viewport', x=width, y=available_height, z=offset)
        start = fetch_ns = local_ns = 0
        if not hit:
            start = monotonic_ns() if self.measuring else 0
            if self.provider:
                data = self.provider.page(self.count, width, height, offset,
                                          window=(self.revision, self.pitch, self.overscan, first, end))
                if self.measuring:
                    local_ns = monotonic_ns() - start
            else:
                data = self.request(self.path, {**self.params, 'width': width, 'height': height, 'offset': offset})
                if self.measuring:
                    fetch_ns = monotonic_ns() - start
            check(isinstance(data, dict), 'Page provider could not prepare this viewport')
            if data.get('revision') != self.revision:
                self.retire()
                raise WorkspaceError('Virtual source publication was replaced. Reopen the workspace.')
            check(data.get('version') == 1 and all(data.get(k) == v for k, v in (
                      ('count', self.count), ('pitch', self.pitch), ('width', width), ('height', height),
                      ('offset', offset), ('first', first), ('end', end))), 'Virtual page disagrees with its publication')
            rows = data['rows']
            seen = set()
            context = dict(width=width, textScale=1, direction='ltr')
            trusted_profile = object()
            check(isinstance(rows, list) and len(rows) == end - first, 'Incomplete virtual page')
            for index, row in enumerate(rows, first):
                display = row['display']
                check(row['index'] == index and row['top'] == index * self.pitch
                      and isinstance(row['key'], str) and row['key'] and row['key'] not in seen,
                      'Invalid row identity or position')
                check(display['coordinates'] == 'absolute-css-px'
                      and display['context'] == context
                      and (display['profile'] is trusted_profile
                           or all(display['profile'].get(k) == v for k, v in self.profile.items())),
                      'Unexpected prepared virtual row context or profile')
                trusted_profile = display['profile']
                seen.add(row['key'])
            self.pages[slot] = rows
            self.placements.pop(slot, None)
        self.session.commit()
        self.offset = offset
        self.last_metrics = dict(count=self.count, offset=offset, first=first, end=end, mounted=end-first,
                                 foilCalls=self.provider.evaluator_calls if self.provider and not hit else 0,
                                 cacheHit=hit, providerStartNs=start, pageFetchNs=fetch_ns, localRecipeNs=local_ns,
                                 pageSource='local-pin' if self.provider else 'eden',
                                 recipePin=self.publication[2] if self.publication else None,
                                 edenPageRequests=int(not hit and not self.provider)) if self.measuring else None
        return dict(kind='fixed-pitch', pane=self.id, slot=slot, rows=self.pages[slot], pitch=self.pitch,
                    height=height, offset=offset, maxOffset=maximum)

    def observe_focus(self, ident):
        if self.retired or self.session.slot is None:
            raise WorkspaceError('Cannot focus a retired or closed pane')
        if ident is not None and (not isinstance(ident, str) or '\0' in ident):
            raise WorkspaceError('Invalid focus identifier')
        seed = self.visible_inputs.get(ident) if ident else None
        same = self.parked is not None and self.parked[0] == ident
        action = self._focus[(seed is not None) | (same << 1)]
        if action == 2:
            self.parked = (ident, seed)
        elif action == 0:
            self.parked = None

    def propose(self, key, value):
        # Supply facts to the pin's compiled transition. The mounted seed
        # takes precedence if a focused field has just come back on screen.
        if self.session.slot is None:
            raise WorkspaceError('Closed workspace session')
        if not isinstance(key, str) or not key or '\0' in key or not isinstance(value, str) or '\0' in value:
            raise WorkspaceError('Expected a text field or identifier')
        seed = self.visible_inputs.get(key)
        mounted = seed is not None
        parked = self.parked is not None and self.parked[0] == key
        if not mounted and parked:
            seed = self.parked[1]
        try:
            size = len(value) if value.isascii() else len(value.encode())
        except UnicodeEncodeError as exc:
            raise WorkspaceError('Invalid Unicode in a virtual field') from exc
        flags = (self.retired | (mounted << 1) | (parked << 2) | ((size > self._limit) << 3)
                 | ((self._lf in value or self._cr in value) << 4) | ((value == seed) << 5))
        action = self._change[flags]
        if action == 2:
            return value
        if action == 1:
            return None
        if action == 3:
            raise WorkspaceError('Virtual source publication was replaced. Reopen the workspace.')
        raise WorkspaceError('Stale or invalid virtual row edit')

    def commit(self, key, value):
        if value is None:
            self.drafts.pop(key, None)
        else:
            self.drafts[key] = value

    def apply(self, drafts):
        staged = [(k, self.propose(k, v)) for k, v in drafts.items()]
        for key, value in staged:
            self.commit(key, value)

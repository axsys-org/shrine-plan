"""Place prepared Goo surfaces in a native workspace without reflowing their nodes."""
import hashlib
import json
import math
from pathlib import Path
from time import monotonic_ns
from prepared_workspace import slider_limit


FONT_DIR = Path(__file__).resolve().parents[2] / 'explorer'
PADDING = 12
GAP = 8


def font_files():
    return {hashlib.sha256(path.read_bytes()).hexdigest(): path.stem
            for path in FONT_DIR.glob('goo-*.ttf')}


def extent(value):
    if not isinstance(value, (int, float)) or not math.isfinite(value) or value < 0:
        raise ValueError(f'Invalid prepared extent: {value!r}')
    return value


_encode_id = json.JSONEncoder(ensure_ascii=False, separators=(',', ':')).encode


def item_id(*parts):
    return _encode_id(parts)


def status_line(key, text, x, y, width):
    return dict(id=key, kind='text', label=text, x=x, y=y, w=width, h=28,
                font='goo-Sans400', size=14, ink='#526347',
                lines=[dict(text=text, x=x + 4, baseline=y + 19)])


class Frame:
    def __init__(self, workspace, fonts, viewport_height=None, scroll=None):
        self.workspace = workspace
        self.fonts = fonts
        self.items = []
        self.targets = {}
        self.surfaces = []
        self.scroll_panes = []
        self.virtual_rows = []
        self.virtual_inputs = {}
        self.panes = {}
        self.viewport_height = viewport_height
        self.scroll = scroll

    def project(self, tree, width):
        self.height = self.place(tree, PADDING, PADDING, width)
        for ident, pane in self.panes.items():
            pane.visible_inputs = self.virtual_inputs[ident]
        return self

    def place(self, tree, x, y, width):
        kind = tree['kind']
        if kind == 'surface':
            return self.surface(tree, x, y, width)
        if kind == 'virtual-source':
            source = tree['source']
            source.measuring = self.workspace.measure_pages
            start = monotonic_ns() if source.measuring else 0
            offset = self.scroll['offset'] if self.scroll and self.scroll['id'] == source.id else source.offset
            available = source.height if self.viewport_height is None else max(0, int(self.viewport_height - y))
            page = source.page(int(width), available, offset)
            self.panes[source.id] = source
            self.virtual_inputs[source.id] = {}
            height = self.fixed_pitch(page, x, y, width, source)
            if source.measuring:
                source.last_metrics.update(prepareStartNs=start, prepareNs=monotonic_ns() - start)
            return height
        if kind == 'status':
            text = tree['text']
            if text:
                self.items.append(status_line(item_id('status', len(self.items)), text, x, y, width))
            return 28 if text else 0
        if kind not in ('column', 'split'):
            raise ValueError(f'Unsupported workspace layout {kind!r}')
        children = tree['children']
        cols = tree['columns'] if kind == 'split' else 1
        gap = tree['gap'] if kind == 'split' else GAP
        widths = tree['childWidths'] if kind == 'split' else [width] * len(children)
        if cols < 1 or len(widths) != len(children):
            raise ValueError('Invalid workspace column widths')
        top = y
        for start in range(0, len(children), cols):
            left, heights = x, []
            for child, child_width in zip(children[start:start + cols], widths[start:start + cols]):
                heights.append(self.place(child, left, top, child_width))
                left += child_width + gap
            top += max(heights) + gap
        return top - y - gap if children else 0

    def fixed_pitch(self, tree, x, y, width, source):
        pane, pitch, height = tree['pane'], tree['pitch'], tree['height']
        self.scroll_panes.append(dict(id=pane, x=x, y=y, w=width, h=height, offset=tree['offset'],
                                      maxOffset=tree['maxOffset'], lineStep=max(1, pitch // 2), wheelBatch=True))
        # A slot stays valid until Foil evicts its immutable row interval.
        # Remember the actual placement too, never the current draft values.
        slot = tree['slot']
        origin = x, y, width, tree['offset']
        prior = source.placements.get(slot)
        if prior and prior[0] == origin:
            _, painted, inputs, rows, source.shapes = prior
            self.virtual_inputs[pane] = inputs
            self.virtual_rows.extend(rows)
            for item in painted:
                clone = item.copy()
                ident = item['id']
                if ident in inputs:
                    clone['value'] = source.drafts.get(ident, inputs[ident])
                    self.targets[ident] = ('virtual-input', source, clone)
                self.items.append(clone)
            if source.measuring:
                source.last_metrics.update(shapesReused=len(rows), shapesBuilt=0)
            return height
        painted = []
        first = len(self.virtual_rows)
        shapes = {}
        prefix = '["node",[' + json.encoder.encode_basestring(pane) + ','
        reused = 0
        for row in tree['rows']:
            top = y + row['top'] - tree['offset']
            clip = dict(x=x, y=top, w=width, h=pitch)
            cached = source.shapes.get(row['key'])
            if cached is None or cached[0] != row:
                cached = (row, self.row_shape(source, row, prefix))
            else:
                reused += 1
            shapes[row['key']] = cached
            for shape, bound in cached[1]:
                item = shape.copy()
                item['x'], item['y'], item['pane'], item['clip'] = x + shape['x'], top + shape['y'], pane, clip
                if shape['lines']:
                    item['lines'] = [dict(line, x=x + line['x'], baseline=top + line['baseline'])
                                     for line in shape['lines']]
                painted.append(item)
                if bound:
                    # An edit can mutate the live item, never the slot template.
                    item = item.copy()
                    ident, seed = item['id'], shape['value']
                    self.virtual_inputs[pane][ident] = seed
                    item['value'] = source.drafts.get(ident, seed)
                    self.targets[ident] = ('virtual-input', source, item)
                self.items.append(item)
            self.virtual_rows.append(dict(pane=pane, index=row['index'], key=row['key'], top=row['top']))
        source.shapes = shapes
        inputs = self.virtual_inputs[pane]
        source.placements[slot] = (origin, painted, inputs,
                                   self.virtual_rows[first:], shapes)
        if source.measuring:
            source.last_metrics.update(shapesReused=reused, shapesBuilt=len(shapes)-reused)
        return height

    def row_shape(self, source, row, prefix):
        key = row['key']
        owner = (source.id, key)
        nodes = row['display']['nodes']
        # An indexed recipe can reuse an already validated single-line field.
        # All dynamic values come from the bound row, including its identity.
        template = source.input_template
        if len(nodes) == 1 and row['inputs'] == [key] and template:
            node = nodes[0]
            sem = node['semantics']
            if (node['id'] == key and node['kind'] == 'input' and sem['role'] == 'textbox'
                    and not sem.get('multiline') and 'editing' not in node and not node['lines']
                    and node['paint'] is template[0] and node['textStyle'] is template[1]
                    and node['box'] == template[2]):
                item = template[3].copy()
                escaped = json.encoder.encode_basestring(key)
                item['id'] = prefix + escaped + '],' + escaped + ']'
                item['label'], item['value'] = sem['label'], sem['value']
                return ((item, True),)
        inputs = set(row['inputs'])
        if (len(inputs) != len(row['inputs']) or not nodes or nodes[0]['id'] != row['key']
                or len({n['id'] for n in nodes}) != len(nodes)):
            raise ValueError('Ambiguous virtual row identity')
        shapes = []
        for node in nodes:
            field = node['id']
            bound = field in inputs
            if bound:
                sem = node['semantics']
                if node['kind'] != 'input' or sem['role'] != 'textbox' or sem.get('multiline') or 'editing' in node:
                    raise ValueError('Virtual pane edit requires a plain single-line textbox')
                inputs.remove(field)
            item = self.node_item(owner, node, {'kind': 'input'} if bound else None, {}, 0, 0, 'ltr')
            if bound and len(nodes) == 1 and not node['lines']:
                source.input_template = (node['paint'], node['textStyle'], node['box'], item)
            shapes.append((item, bound))
        if inputs:
            raise ValueError('Virtual row binding absent from prepared display')
        return shapes

    def surface(self, tree, x, y, width):
        owner, bundle = tree['owner'], tree['bundle']
        display = bundle['display']
        if display['coordinates'] != 'absolute-css-px':
            raise ValueError('Unknown prepared coordinate system')
        height = extent(display['height'])
        self.surfaces.append(tree)
        bindings = {}
        for control in bundle.get('controls', []):
            binding = control['binding']
            if binding['presented']:
                key = binding['nodeId']
                if key in bindings:
                    raise ValueError(f'Duplicate presented binding {key!r}')
                bindings[key] = binding
        if tree.get('member') is not None:
            key = item_id('member', owner, tree['member'])
            selected = tree.get('selected', False)
            self.items.append(dict(id=key, kind='member', action=True, x=x, y=y, w=width,
                                   h=height, radius=4, border=2 if selected else 0,
                                   stroke='#628cf4', fill='#f0f7f7' if selected else '#ffffff'))
            self.targets[key] = ('select', tree['member'])
        drafts = self.workspace.inputs(owner)
        seen = set()
        for node in display['nodes']:
            node_id = node['id']
            if node_id in seen or (node['parentId'] is not None and node['parentId'] not in seen):
                raise ValueError('Invalid prepared node order or duplicate ID')
            seen.add(node_id)
            self.node(owner, node, bindings.get(node_id), drafts, x, y, bundle['context']['direction'])
        if bindings.keys() - seen:
            raise ValueError('A presented control has no display node')
        return height

    def node(self, owner, node, binding, drafts, x, y, direction):
        item = self.node_item(owner, node, binding, drafts, x, y, direction)
        self.items.append(item)
        if item.get('action'):
            if node['kind'] == 'input':
                self.targets[item['id']] = ('input', owner, node['id'], item)
            else:
                self.targets[item['id']] = ('activate', owner, node['id'])

    def node_item(self, owner, node, binding, drafts, x, y, direction):
        kind = node['kind']
        paint, box, style, sem = (node[k] for k in ('paint', 'box', 'textStyle', 'semantics'))
        if kind not in ('group', 'text', 'code', 'button', 'input', 'bar'):
            raise ValueError(f'Unsupported prepared node {kind!r}')
        if kind == 'input' and (sem['role'] not in ('textbox', 'slider', 'checkbox', 'switch') or sem.get('multiline')):
            raise ValueError(f'Unsupported prepared editor {sem["role"]!r}')
        if (paint['version'], paint['units'], paint['colorSpace']) != (1, 'css-px', 'srgb'):
            raise ValueError('Unsupported prepared paint recipe')
        font = self.fonts.get(style['fontSHA256'])
        if font is None:
            raise ValueError(f'Pinned Goo font is unavailable: {style["fontId"]}')
        key = item_id('node', owner, node['id'])
        item = dict(id=key, kind=kind, x=x + box['x'], y=y + box['y'],
                    w=extent(box['width']), h=extent(box['height']), label=sem['label'],
                    ink=paint['foreground'], font=font, size=style['fontSize'],
                    letterSpacing=style['letterSpacing'], radius=paint['corners'].get('radius', 0),
                    stroke=paint['border']['color'], border=paint['border']['width'])
        background = paint['background']
        if background['kind'] == 'solid':
            item['fill'] = background['color']
        elif background['kind'] == 'linear-gradient':
            stops = background['stops']
            if (background['angleDegrees'] != 90 or len(stops) != 2
                    or stops[0]['offset'] != stops[1]['offset'] or not math.isfinite(stops[0]['offset'])):
                raise ValueError('Unsupported prepared gradient')
            item.update(fill=stops[0]['color'], endFill=stops[1]['color'],
                        fillStop=max(0, min(1, stops[0]['offset'])))
        elif background['kind'] != 'none':
            raise ValueError(f'Unsupported background {background["kind"]!r}')
        lines = []
        for line in node['lines']:
            for run in line.get('runs') or [line]:
                if run.get('resolved'):
                    raise ValueError('Styled text fragments require a native rich-text painter')
                lines.append(dict(text=run['text'], x=x + run['textX'],
                                  baseline=y + run['baseline'], width=run['box']['width']))
        item['lines'] = lines
        if kind == 'bar':
            item['range'] = sem['range']
        if kind in ('input', 'button'):
            expected = ('input',) if kind == 'input' else ('invoke', 'become', 'invoke-and-become')
            enabled = binding is not None and binding['kind'] in expected and binding.get('enabled', True)
            item.update(enabled=enabled, action=enabled)
        if kind == 'input':
            item['value'] = drafts.get(node['id'], sem['value'])
            if sem['role'] == 'slider':
                item.update(kind='slider', maximum=slider_limit(sem), rtl=direction == 'rtl')
            elif sem['role'] in ('checkbox', 'switch'):
                values = ('true', 'false', 'mixed') if sem['role'] == 'checkbox' else ('true', 'false')
                if (sem['value'] not in values or type(sem['checked']) is not bool
                        or sem['checked'] != (sem['value'] == 'true') or item['value'] not in values):
                    raise ValueError('Prepared boolean control and input value disagree')
                item.update(kind=sem['role'], rtl=direction == 'rtl')
        return item

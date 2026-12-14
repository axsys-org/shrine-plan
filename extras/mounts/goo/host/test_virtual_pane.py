import os
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import Mock, patch

from local_recipe import ABI, TEMPLATE_ABI, LocalRecipe, PreparedRowTemplate, RecipeRegistry
from prepared_workspace import Workspace, WorkspaceError
from scene_worker import SceneSession
from virtual_pane import FixedPitchPane


class VirtualPaneChecks(unittest.TestCase):
    def setUp(self):
        entry = dict(id='ledger', revision='A', count=100000, pitch=48, height=240,
                     overscan=2, initialOffset=0, page='/ledger/page')
        self.calls = []
        self.entry = entry
        self.pane = FixedPitchPane(entry, self.page_from_source, {})

    def page_from_source(self, path, query):
        self.calls.append(query)
        width, height, offset = (query[k] for k in ('width', 'height', 'offset'))
        pitch, count = self.entry['pitch'], self.entry['count']
        first = max(0, offset // pitch - 2) if height else offset // pitch
        end = min(count, (offset + height + pitch - 1) // pitch + 2) if height else first
        display = dict(coordinates='absolute-css-px', context=dict(width=width, textScale=1, direction='ltr'), profile={})
        rows = [dict(index=i, top=i * pitch, key=f'row-{i}', display=display) for i in range(first, end)]
        return dict(version=1, revision=self.entry['revision'], count=count, pitch=pitch, width=width,
                    height=height, offset=offset, first=first, end=end, rows=rows)

    def test_middle_range_reuses_rows_when_scrolled_one_pixel(self):
        pane = self.pane
        pane.measuring = True
        a = pane.page(616, 736, 240001)
        b = pane.page(616, 736, 240002)
        self.assertEqual(len(self.calls), 1)
        self.assertEqual([r['index'] for r in a['rows']], list(range(4998, 5008)))
        self.assertIs(a['rows'], b['rows'])
        self.assertEqual(b['offset'], 240002)
        self.assertEqual((pane.last_metrics['cacheHit'], pane.last_metrics['pageFetchNs']), (True, 0))
        pane.page(300, 110, 240002)
        self.assertEqual(len(self.calls), 2)
        bottom = pane.page(300, 240, 0x7fffffff)
        self.assertEqual(bottom['rows'][-1]['index'], 99999)
        self.assertEqual(bottom['offset'], 100000 * 48 - 240)

    def test_drafts_and_one_parked_input_outlive_all_four_pages(self):
        pane = self.pane
        pane.page(600, 240, 0)
        pane.visible_inputs = {'A/row-0/editor': 'a', 'A/row-1/editor': 'b'}
        pane.observe_focus('A/row-0/editor')
        pane.apply({'A/row-0/editor': 'edited'})
        for i in range(1, 6):
            pane.page(600, 240, 240 * i)
        pane.visible_inputs = {}
        with patch.object(pane.session, 'stage', side_effect=AssertionError('Re-entered PLAN on focus or edit')):
            pane.observe_focus('A/row-0/editor')
            pane.observe_focus('A/row-0/editor')
            pane.apply({'A/row-0/editor': 'while parked'})
        self.assertEqual(pane.parked, ('A/row-0/editor', 'a'))
        pane.apply({'A/row-0/editor': 'edited again'})
        self.assertEqual(len(pane.pages), 4)
        with self.assertRaises(WorkspaceError):
            pane.apply({'A/row-0/editor': 'partial update', 'A/row-1/editor': 'stale'})
        self.assertEqual(pane.drafts, {'A/row-0/editor': 'edited again'})
        pane.page(600, 240, 0)
        self.assertEqual(len(self.calls), 7)
        pane.apply({'A/row-0/editor': 'a'})
        self.assertEqual(pane.drafts, {})
        pane.observe_focus(None)
        with self.assertRaises(WorkspaceError):
            pane.apply({'A/row-0/editor': 'retired'})

    def test_virtual_text_limit_counts_bytes_and_invalid_batches_preserve_drafts(self):
        pane = self.pane
        pane.visible_inputs = {'field': 'seed', 'other': ''}
        full = '😀' * 16384
        pane.apply({'field': full})
        for bad in (full + 'a', 'a' * 65537, 'a\nb', '\r', '\0', '\ud800', None, 4):
            with self.assertRaises(WorkspaceError):
                pane.apply({'field': 'partial', 'other': bad})
            self.assertEqual(pane.drafts, {'field': full})
        pane.apply({'field': 'seed'})
        self.assertFalse(pane.drafts)

    def test_generation_change_cannot_attach_old_cache_or_edit(self):
        self.pane.page(600, 240, 0)
        self.entry['revision'] = 'B'
        with self.assertRaisesRegex(WorkspaceError, 'publication'):
            self.pane.page(600, 240, 4800)
        with self.assertRaisesRegex(WorkspaceError, 'publication'):
            self.pane.page(600, 240, 0)
        replacement = FixedPitchPane(self.entry, self.page_from_source, {})
        self.assertNotEqual(self.pane.id, replacement.id)
        with self.assertRaises(WorkspaceError):
            replacement.apply({'A/row-0/editor': 'old draft'})

    def test_installed_pin_owns_cache_generation_and_rejected_pages_stay_local(self):
        pin = dict(version=1, abi=ABI, pin='bc' * 32)
        declared = dict(self.entry, localRecipe=pin)
        local = Mock()
        local.page.side_effect = lambda count, width, height, offset, **kwargs: self.page_from_source(
            '', dict(width=width, height=height, offset=offset))
        registry = Mock()
        registry.resolve.return_value = local
        http = Mock(side_effect=AssertionError('Unexpected HTTP page request'))
        pane = FixedPitchPane(declared, http, {}, registry=registry)
        pane.measuring = True
        pane.page(600, 240, 4800)
        self.assertEqual((pane.last_metrics['pageSource'], pane.last_metrics['pageFetchNs'],
                          pane.last_metrics['recipePin']), ('local-pin', 0, pin['pin']))
        self.assertGreater(pane.last_metrics['localRecipeNs'], 0)
        pane.page(600, 240, 4800)
        self.assertTrue(pane.last_metrics['cacheHit'])
        self.assertEqual(pane.last_metrics['localRecipeNs'], 0)
        local.page.side_effect = None
        local.page.return_value = None
        with self.assertRaisesRegex(WorkspaceError, 'prepare this viewport'):
            pane.page(600, 240, 7000)
        self.assertEqual(len(pane.pages), 1)
        self.assertNotEqual(pane.id, self.pane.id)
        replacement = FixedPitchPane(dict(declared, localRecipe=dict(pin, pin='de'*32)), http, {}, registry=registry)
        self.assertNotEqual(pane.id, replacement.id)
        bad = dict(declared, localRecipe=dict(pin, pin='../../evil'))
        with self.assertRaisesRegex(WorkspaceError, 'Invalid published'):
            FixedPitchPane(bad, http, {}, registry=registry)

    def test_uninstalled_recipe_uses_the_declared_http_page(self):
        with TemporaryDirectory() as directory, patch.dict('os.environ', PETAFAB_RECIPE_DIR=directory):
            registry = RecipeRegistry()
            pin = dict(version=1, abi=ABI, pin='ad'*32, mount='ignored', entry='ignored')
            pane = FixedPitchPane(dict(self.entry, localRecipe=pin), self.page_from_source, {}, registry=registry)
            pane.measuring = True
            pane.page(600, 240, 0)
            self.assertEqual((pane.last_metrics['pageSource'], pane.last_metrics['edenPageRequests']), ('eden', 1))
            self.assertEqual(registry.providers, {})

    def test_prepared_template_rebinds_whole_values_and_shares_static_paint(self):
        template = PreparedRowTemplate(dict(slots=2, fragments=[
            '{"key":', 1, ',"nodes":[{"id":', 1, ',"value":', 2,
            ',"paint":{"label":"NaN","width":1}}]}']))
        text = 'a "quoted" value\n雪'
        value = dict(rows=[['first', text], ['second', None]], revision='A')
        a, b = template.expand(value)['rows']
        self.assertEqual(a['key'], a['nodes'][0]['id'])
        self.assertEqual(a['nodes'][0]['value'], text)
        self.assertEqual(b['key'], 'second')
        self.assertIsNone(b['nodes'][0]['value'])
        self.assertIsNot(a['nodes'][0], b['nodes'][0])
        self.assertIs(a['nodes'][0]['paint'], b['nodes'][0]['paint'])
        self.assertEqual(value['rows'][0], ['first', text])
        with self.assertRaisesRegex(WorkspaceError, 'number of prepared row bindings'):
            template.expand(dict(rows=[['missing value']]))
        for malformed in (['{"x":', 3, '}'], ['{"x":"', 1, '"}'], ['{"x":NaN}']):
            with self.subTest(malformed=malformed), self.assertRaises(ValueError):
                PreparedRowTemplate(dict(slots=2, fragments=malformed))

    def test_installed_recipe_is_resolved_by_both_abi_and_pin(self):
        with TemporaryDirectory() as directory, patch.dict('os.environ', PETAFAB_RECIPE_DIR=directory):
            digest = 'ab' * 32
            (Path(directory) / digest).touch()
            registry = RecipeRegistry()
            full = registry.resolve((1, ABI, digest))
            template = registry.resolve((1, TEMPLATE_ABI, digest))
            self.assertIsNot(full, template)
            self.assertIs(template, registry.resolve((1, TEMPLATE_ABI, digest)))
            registry.retain([(1, TEMPLATE_ABI, digest)])
            self.assertEqual(registry.providers, {(1, TEMPLATE_ABI, digest): template})

    def test_indexed_rows_use_only_the_geometry_and_bindings_declared_by_the_pin(self):
        indexed = dict(revision='A', pitch=32, overscan=1,
                       bindings=[['index'], ['top'], ['width'], ['formatIndex', 1, 'row "', '"']])
        spec = dict(slots=4, indexed=indexed, fragments=[
            '{"index":', 1, ',"top":', 2, ',"width":', 3, ',"key":', 4, '}'])
        window = ('A', 32, 1, 7, 9)
        template = PreparedRowTemplate(spec)
        result = template.indexed_page(10, 123, 32, 256, window)
        self.assertEqual(result['rows'], [
            dict(index=7, top=224, width=123.0, key='row "8"'),
            dict(index=8, top=256, width=123.0, key='row "9"')])
        self.assertIsNone(template.indexed_page(10, 123, 32, 256, ('B', *window[1:])))
        self.assertIsNone(template.indexed_page(10, 123, 32, 256, ('A', 64, *window[2:])))
        self.assertIsNone(template.indexed_page(10, 123, 32, 256, ('A', 32, 2, 7, 9)))

        # A newer producer may add an operation. Its ordinary Foil page is
        # still authoritative and the compact template can expand that reply.
        unknown = dict(indexed, bindings=[*indexed['bindings'][:3], ['futureOperation']])
        fallback = PreparedRowTemplate(dict(spec, indexed=unknown))
        self.assertIsNone(fallback.indexed_page(10, 123, 32, 256, window))
        self.assertEqual(fallback.expand(dict(rows=[[7, 224, 123.0, 'custom']]))['rows'][0]['key'], 'custom')

    def test_local_heap_page_default_is_linux_only_and_respects_the_parent(self):
        for platform, parent, expected in [('linux', {}, '0'), ('linux', {'PL_HEAP_HUGE': '1'}, '1'),
                                           ('darwin', {}, None)]:
            with self.subTest(platform=platform, parent=parent), patch.dict(os.environ, parent, clear=True), \
                    patch('local_recipe.sys.platform', platform), \
                    patch('local_recipe.subprocess.Popen', side_effect=OSError('fixture')) as launch:
                provider = LocalRecipe('fixture', '00' * 32)
                with self.assertRaisesRegex(WorkspaceError, 'fixture'):
                    provider.page(10, 500, 240, 80)
                self.assertEqual(launch.call_args.kwargs['env'].get('PL_HEAP_HUGE'), expected)
                self.assertEqual(dict(os.environ), parent)

    def test_indexed_discovery_releases_worker_and_dynamic_fallback_reopens_it(self):
        provider = LocalRecipe('fixture', '00' * 32, TEMPLATE_ABI)
        discovery = dict(slots=1, fragments=['{"index":', 1, '}'], indexed=dict(
            revision='A', pitch=10, overscan=0, bindings=[['index']]))
        calls = []

        def evaluate(*request):
            provider.evaluator_calls += 1
            calls.append(request)
            return discovery if request == (0, 0, 0, 0) else dict(rows=[[5]])

        with (patch.object(provider, '_ensure_worker') as open_worker,
              patch.object(provider, '_stop_worker') as stop_worker,
              patch.object(provider, '_call', side_effect=evaluate)):
            for index in (3, 4):
                page = provider.page(9, 30, 10, index * 10, window=('A', 10, 0, index, index + 1))
                self.assertEqual(page['rows'], [dict(index=index)])
                self.assertEqual(provider.evaluator_calls, int(index == 3))
            open_worker.assert_called_once_with()
            stop_worker.assert_called_once_with()
            page = provider.page(9, 30, 10, 50, window=('B', 10, 0, 5, 6))
            self.assertEqual(page['rows'], [dict(index=5)])
            self.assertEqual(open_worker.call_count, 2)
            self.assertEqual(provider.evaluator_calls, 1)
            self.assertEqual(calls, [(0, 0, 0, 0), (9, 30, 10, 50)])

    def test_resident_protocol_checks_pin_and_handles_whitespace_in_framed_json(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / 'fixture'
            path.write_text("""#!/usr/bin/env python3
import struct, sys
output = sys.stdout.buffer
output.write(b'GPR1' + bytes(32) + b'\\x01')
output.flush()
while message := sys.stdin.buffer.read(16):
    count, width, height, offset = struct.unpack('<4I', message)
    data = ('{\\n  "offset": %d\\n}' % offset).encode()
    output.write(struct.pack('<I', len(data)) + data)
    output.flush()
""")
            path.chmod(0o700)
            wrong = LocalRecipe(path, 'de' * 32)
            with self.assertRaisesRegex(WorkspaceError, 'published pin'):
                wrong.page(10, 500, 240, 80)
            self.assertIsNone(wrong.worker)
            provider = LocalRecipe(path, '00' * 32)
            try:
                self.assertEqual(provider.page(10, 500, 240, 80), {'offset': 80})
                worker = provider.worker
                self.assertEqual(provider.page(10, 500, 240, 160), {'offset': 160})
                self.assertIs(worker, provider.worker)
            finally:
                provider.close()
            self.assertIsNotNone(worker.returncode)

    def test_two_virtual_panes_below_a_native_header_keep_independent_edits(self):
        entry = Mock()
        entry.headers.get_content_type.return_value = 'application/json'
        entry.read.return_value = b'{"version":1,"target":"/ledger","view":"/v"}'
        with patch('prepared_workspace.urlopen') as opened:
            opened.return_value.__enter__.return_value = entry
            workspace = Workspace('http://localhost/panes')
        session = SceneSession(workspace)
        font = next(iter(session.fonts))
        snap = dict(subject='/ledger', target='/ledger', life='1', expected='1', displayed='1', publication='1')
        pane = dict(self.entry, kind='fixed-pitch-pane')
        split = dict(kind='split', children=[dict(pane, key='left'), dict(pane, key='right')])
        body = dict(kind='pane', key='body', children=[dict(kind='native', node='0'), split])
        root = dict(kind='pane', snapshot=snap, description=[body])

        def display(size, ident, kind, label):
            style = dict(fontSHA256=font, fontSize=14, letterSpacing=0)
            paint = dict(version=1, units='css-px', colorSpace='srgb', foreground='#222222',
                         corners={}, border=dict(color='#222222', width=0), background=dict(kind='none'))
            node = dict(id=ident, parentId=None, kind=kind, textStyle=style, paint=paint,
                        box=dict(x=0, y=0, width=240, height=30), lines=[],
                        semantics=dict(label=label, role='textbox' if kind == 'input' else 'text', value=label))
            return dict(nodes=[node], coordinates='absolute-css-px', profile=workspace.profile, height=30,
                        context=dict(width=size, textScale=1, direction='ltr'))

        def render(target, size, scale, **selector):
            if 'node' not in selector:
                return root
            header = display(size, 'heading', 'text', 'Ledger')
            return dict(view='/v', snapshot=snap, controls=[], display=header, context=header['context'])

        def page(path, params):
            data = self.page_from_source(path, params)
            for row in data['rows']:
                key = row['key']
                row.update(display=display(data['width'], key, 'input', key), inputs=[key])
            return data

        workspace._render, workspace._request = render, page
        workspace.measure_pages = True
        session.event(dict(type='viewport', width=1000, height=760))
        left, right = session.frame.scroll_panes
        self.assertEqual([(p['x'], p['y'], p['w']) for p in (left, right)], [(12, 50, 482), (506, 50, 482)])

        def field(pane_id):
            return next(i for i in session.frame.items if i.get('pane') == pane_id and i['label'] == 'row-0')

        a, b = field(left['id']), field(right['id'])
        self.assertNotEqual(a['id'], b['id'])
        self.assertEqual(a['clip'], dict(x=12, y=50, w=482, h=48))
        session.apply_drafts({a['id']: 'left draft', b['id']: 'right draft'})
        with self.assertRaises(WorkspaceError):
            session.apply_drafts({a['id']: 'partial', b['id']: 'multi\nline'})
        self.assertEqual((a['value'], b['value']), ('left draft', 'right draft'))
        for field_item, pane in ((a, left), (b, right)):
            source = session.frame.panes[pane['id']]
            self.assertEqual(source.drafts, {field_item['id']: field_item['value']})
            templates = next(iter(source.placements.values()))[1]
            self.assertEqual(templates[0]['value'], 'row-0')
        session.event(dict(type='scroll', id=left['id'], offset=240, focus=a['id']))
        self.assertNotIn(a['id'], session.frame.targets)
        self.assertEqual(field(right['id'])['value'], 'right draft')
        self.assertEqual(session.frame.panes[right['id']].last_metrics['shapesBuilt'], 0)
        self.assertGreater(session.frame.panes[left['id']].last_metrics['shapesReused'], 0)
        session.apply_drafts({a['id']: 'left, still focused'})
        session.event(dict(type='scroll', id=left['id'], offset=0, focus=a['id']))
        self.assertEqual(field(left['id'])['value'], 'left, still focused')
        self.assertEqual(field(right['id'])['value'], 'right draft')
        self.assertEqual(len(self.calls), 3)
        retired = session.frame.panes[left['id']]
        split['children'] = [split['children'][1]]
        session.event(dict(type='viewport', width=1000, height=760))
        self.assertEqual(field(right['id'])['value'], 'right draft')
        self.assertTrue(retired.retired)
        with self.assertRaisesRegex(WorkspaceError, 'publication'):
            retired.apply({a['id']: 'stale edit'})

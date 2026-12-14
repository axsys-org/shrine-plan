"""Guarded actions must keep the exact invocation and arguments across an uncertain retry."""
import io
import unittest
from types import SimpleNamespace
from urllib.error import HTTPError
from unittest.mock import Mock, patch

from prepared_workspace import Surface, Workspace, WorkspaceError, checked_bindings, slider_limit
from scene_worker import SceneSession


class WorkspaceActions(unittest.TestCase):
    def setUp(self):
        entry = Mock()
        entry.headers.get_content_type.return_value = 'text/html'
        entry.read.return_value = b'<main class="goo-session" data-target="/in" data-view="/app" data-workspace="/ws"></main>'
        with patch('prepared_workspace.urlopen') as opened:
            opened.return_value.__enter__.return_value = entry
            self.workspace = Workspace('http://localhost/app')
        self.assertEqual((self.workspace.target, self.workspace.view, self.workspace.workspace), ('/in', '/app', '/ws'))
        self.workspace._request = Mock()
        snap = dict(subject='/record', target='/object', life='1', expected='22', displayed='33', publication='44')
        self.receipt = {**snap, 'expected': '23', 'displayed': '34', 'recipePublication': '5',
                        'projectionSeq': 80, 'coveredOperationIds': []}
        nodes, controls = [], []
        for node_id, kind, slot, route in [('a', 'input', '/title', '1'), ('b', 'input', '/body', '2'),
                                          ('c', 'invoke-and-become', '/read', '3'), ('d', 'become', '/editor', '4')]:
            is_input = kind == 'input'
            nodes.append(dict(id=node_id, kind='input' if is_input else 'button', semantics=dict(value=node_id)))
            binding = dict(version=1, kind=kind, nodeId=node_id, route=route, slot=slot, captures=[], presented=True)
            controls.append(dict(id=node_id, kind='input' if is_input else 'action', control=route, slot=slot,
                                 invoke=kind.startswith('invoke'), become=kind.endswith('become'), captures=[], binding=binding))
        self.bundle = dict(view='/v', snapshot=snap, display=dict(nodes=nodes), controls=controls)
        bindings, seeds = checked_bindings(self.bundle)
        self.workspace._surfaces['surface'] = Surface('pane', 'selector', True, self.bundle, bindings, seeds)

    def test_closing_a_session_releases_its_root_and_rejects_stale_use(self):
        from foil_session import Session
        w = self.workspace
        w.input('surface', 'a', 'private draft')
        w.close()
        w.close()
        next_session = Session()
        with self.assertRaisesRegex(WorkspaceError, 'Closed'):
            w.input('surface', 'a', 'late arrival')
        self.assertEqual(next_session.send('initial', 'scope', 'row')[2], [])
        next_session.close()

    def test_typed_fields_round_trip_without_json_or_reserved_names(self):
        w = self.workspace
        s = w._surfaces['surface']
        s.bindings['error'] = s.bindings.pop('b')
        s.seeds['error'] = s.seeds.pop('b')
        with patch('json.dumps', side_effect=AssertionError('Serialized workspace event')), \
             patch('json.loads', side_effect=AssertionError('Parsed workspace reply')):
            w.input('surface', 'error', 'Résumé 🙂')
            with self.assertRaises(WorkspaceError):
                w.update_inputs([('surface', 'error', 'partial'), ('surface', 'a', 42)])
            self.assertEqual(w.inputs('surface'), {'a': 'a', 'error': 'Résumé 🙂'})
            w.input('surface', 'error', 'b')
            self.assertFalse(w._draft_owners)

    def test_local_become_posts_nothing(self):
        self.workspace.activate('surface', 'd')
        self.workspace._request.assert_not_called()
        self.assertEqual(self.workspace._recipes['pane'], '/editor')
        with self.assertRaises(WorkspaceError):
            self.workspace.activate('surface', 'd')

    def test_rejected_save_keeps_draft_and_original_recipe(self):
        w = self.workspace
        w.input('surface', 'b', 'unsaved')
        w._request.side_effect = HTTPError('', 409, 'stale', {}, io.BytesIO(b'object changed'))
        with self.assertRaisesRegex(WorkspaceError, '409'):
            w.activate('surface', 'c')
        self.assertEqual(w.inputs('surface'), {'a': 'a', 'b': 'unsaved'})
        self.assertEqual(w.last_action['status'], 409)
        self.assertNotIn('pane', w._recipes)
        with self.assertRaisesRegex(WorkspaceError, 'Unsaved input'):
            w.activate('surface', 'd')

    def test_retry_preserves_form_and_advances_only_after_receipt(self):
        w = self.workspace
        w.input('surface', 'a', 'δοκιμή')
        w._request.side_effect = [ConnectionResetError(), self.receipt]
        with self.assertRaisesRegex(WorkspaceError, 'unknown'):
            w.activate('surface', 'c')
        with self.assertRaisesRegex(WorkspaceError, 'pending save'):
            w.input('surface', 'a', 'different text')
        receipt = w.activate('surface', 'c')
        first, second = w._request.call_args_list
        self.assertEqual(first, second)
        form = dict(receipt['form'])
        self.assertTrue(form.pop('invocation'))
        self.assertEqual(form, dict(target='/record', subject='/object', view='/v', expected='22', displayed='33',
                                    publication='44', control='3', **{'input:/title':'δοκιμή', 'input:/body':'b'}))
        self.assertEqual((w._recipes['pane'], receipt['receipt']), ('/read', self.receipt))
        self.assertFalse(w._draft_owners)

    def test_malformed_200_keeps_pending_invocation_and_draft(self):
        w = self.workspace
        w.input('surface', 'b', 'unsaved')
        w._request.side_effect = [{'ok': True}, {**self.receipt, 'subject': '/another'}, self.receipt]
        for _ in range(2):
            with self.assertRaisesRegex(WorkspaceError, 'outcome unknown'):
                w.activate('surface', 'c')
            self.assertEqual(w.inputs('surface')['b'], 'unsaved')
        self.assertEqual(w.activate('surface', 'c')['receipt'], self.receipt)
        self.assertEqual(w._request.call_args_list, [w._request.call_args] * 3)

    def test_invalid_binding_route_is_rejected(self):
        self.bundle['controls'][2]['binding']['route'] = '99'
        with self.assertRaisesRegex(WorkspaceError, 'binding'):
            checked_bindings(self.bundle)

    def test_batch_preserves_draft_on_refused_navigation_and_uncertain_save(self):
        w = self.workspace
        session = SceneSession(w)
        item = {'id': 'field', 'value': 'b'}
        session.frame = SimpleNamespace(targets={'field': ('input', 'surface', 'b', item),
                                                 'local': ('activate', 'surface', 'd'),
                                                 'save': ('activate', 'surface', 'c')},
                                        items=[item], panes={})
        session.apply_drafts({'field': 'new'})
        self.assertEqual(session.frame.items[0]['value'], 'new')
        with self.assertRaisesRegex(WorkspaceError, 'Unsaved input'):
            session.event({'type': 'activate', 'id': 'local'})
        w._request.assert_not_called()
        w._request.side_effect = [TimeoutError(), self.receipt]
        with self.assertRaisesRegex(WorkspaceError, 'unknown'):
            session.event({'type': 'activate', 'id': 'save'})
        self.assertTrue(w.inputs_locked)
        with self.assertRaisesRegex(WorkspaceError, 'pending save'):
            session.apply_drafts({'field': 'another edit'})
        self.assertEqual(session.frame.items[0]['value'], 'new')
        result = w.activate('surface', 'c')
        self.assertEqual(result['form']['input:/body'], 'new')
        self.assertFalse(w.inputs_locked)
        first, retry = w._request.call_args_list
        self.assertEqual(first, retry)

    def test_stale_field_rejects_the_whole_batch(self):
        w = self.workspace
        with self.assertRaisesRegex(WorkspaceError, 'not presented'):
            w.update_inputs([('surface', 'a', 'changed'), ('surface', 'retired', 'bad')])
        self.assertEqual(w.inputs('surface'), {'a': 'a', 'b': 'b'})

    def test_slider_cannot_submit_a_value_outside_its_displayed_range(self):
        w = self.workspace
        s = w._surfaces['surface']
        s.seeds['b'] = ''
        s.slider_limits['b'] = slider_limit({'value': '', 'range': {'minimum': 0, 'maximum': 12.0, 'value': 0}})
        for invalid in ('13', '-1', '1.2', '٢', '1' * 5000):
            with self.subTest(invalid=invalid[:8]), self.assertRaises(WorkspaceError):
                w.update_inputs([('surface', 'a', 'changed'), ('surface', 'b', invalid)])
            self.assertEqual(w.inputs('surface'), {'a': 'a', 'b': ''})
        w.input('surface', 'b', '0')
        self.assertEqual(w.inputs('surface')['b'], '0')
        w.input('surface', 'b', '')
        self.assertFalse(w._draft_owners)

    def test_guarded_boolean_fields_accept_only_canonical_strings(self):
        w = self.workspace
        s = w._surfaces['surface']
        s.boolean_fields = {'a', 'b'}
        s.seeds = {'a': 'false', 'b': 'true'}
        for invalid in ('yes', '0', 'False', '', 1):
            with self.subTest(invalid=invalid), self.assertRaises(WorkspaceError):
                w.update_inputs([('surface', 'a', 'true'), ('surface', 'b', invalid)])
            self.assertEqual(w.inputs('surface'), s.seeds)
        w.update_inputs([('surface', 'a', 'true'), ('surface', 'b', 'false')])
        w._request.return_value = self.receipt
        posted = w.activate('surface', 'c')['form']
        self.assertEqual((posted['input:/title'], posted['input:/body']), ('true', 'false'))
        self.assertEqual((posted['expected'], posted['displayed'], posted['publication']), ('22', '33', '44'))

    def test_reverting_the_last_field_releases_the_owner(self):
        w = self.workspace
        w.update_inputs([('surface', 'a', 'changed'), ('surface', 'b', 'changed')])
        w.update_inputs([('surface', 'a', 'a'), ('surface', 'b', 'b')])
        w.activate('surface', 'd')
        self.assertEqual(w._recipes['pane'], '/editor')


if __name__ == '__main__':
    unittest.main()

"""In-process comparison oracle for the legacy preparation benchmark and tests.

Published windows use goo_stage/workspace through the native renderer.
"""
import math
from prepared_scene import Frame, PADDING, font_files
from prepared_workspace import Workspace


class SceneSession:
    def __init__(self, workspace):
        self.workspace = workspace
        self.fonts = font_files()
        self.width = None
        self.height = None
        self.frame = None
        self.tree = None

    def apply_drafts(self, drafts):
        if not self.frame or not isinstance(drafts, dict):
            raise ValueError('Drafts require a displayed workspace')
        frame = self.frame
        updates, staged = [], []
        for ident, value in drafts.items():
            target = frame.targets.get(ident)
            if target and target[0] == 'virtual-input':
                _, pane, item = target
            elif target and target[0] == 'input' and isinstance(value, str):
                _, owner, field, item = target
                updates.append((owner, field, value))
                staged.append((None, ident, None, item, value))
                continue
            else:
                pane = next((p for p in frame.panes.values() if p.parked and p.parked[0] == ident), None)
                if pane is None:
                    raise ValueError('Draft does not name a presented input')
                item = None
            staged.append((pane, ident, pane.propose(ident, value), item, value))
        # A late rejection must leave every pane and its painted values intact.
        if updates:
            self.workspace.update_inputs(updates)
        for pane, key, change, item, value in staged:
            if pane is not None:
                pane.commit(key, change)
            if item is not None:
                item['value'] = value

    def event(self, event):
        kind = event['type']
        panes = getattr(self.frame, 'panes', {})
        if kind == 'viewport':
            size = event['width'], event['height']
            if not all(isinstance(n, (int, float)) and math.isfinite(n) and 0 < n <= 100000 for n in size):
                raise ValueError('Invalid viewport')
            self.width = max(1, size[0] - 2 * PADDING)
            self.height = max(0, size[1] - 2 * PADDING)
        elif kind == 'scroll':
            if (event.get('id') not in panes or type(event.get('offset')) is not int
                    or not 0 <= event['offset'] <= 0x7fffffff or self.frame is None):
                raise ValueError('Invalid virtual pane scroll')
        else:
            target = self.frame.targets.get(event['id']) if self.frame else None
            if target is None:
                raise ValueError('This control is no longer presented')
            op, *args = target
            if kind == 'activate' and op == 'select':
                self.workspace.select(*args)
            elif kind == 'activate' and op == 'activate':
                self.workspace.activate(*args)
            elif kind == 'input' and op in ('input', 'virtual-input') and isinstance(event['value'], str):
                self.apply_drafts({event['id']: event['value']})
                return
            else:
                raise ValueError('Event and presented binding disagree')
        if kind in ('viewport', 'scroll'):
            for pane in panes.values():
                pane.observe_focus(event.get('focus'))
        tree = self.tree if kind == 'scroll' else self.workspace.layout(self.width)
        frame = Frame(self.workspace, self.fonts, self.height + PADDING, event if kind == 'scroll' else None)
        self.frame = frame.project(tree, self.width)
        self.tree = tree

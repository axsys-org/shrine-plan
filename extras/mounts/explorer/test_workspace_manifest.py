"""Explorer's workspace schema and explicit mount-hook registrations."""
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

BAG = Path(__file__).resolve().parent
sys.path.insert(0, str(BAG.parents[2] / 'x'))
from eden_mounts import select


class WorkspaceManifestTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def test_prepared_workspaces_do_not_publish_gallery_or_geometry(self):
        for name in ('hello-grove', 'virtual-ledger'):
            with self.subTest(mount=name):
                names = {m.name for m in select(BAG.parents[1], [name])}
                self.assertIn('goo-core', names)
                self.assertFalse({'goo', 'geometry', 'goo-paint'} & names)

    def test_gallery_includes_the_same_core_modules(self):
        mounts = select(BAG.parents[1], ['goo'])
        core = next(m for m in mounts if m.name == 'goo-core')
        for module in ('goo_app/compile', 'goo_app/gui'):
            self.assertTrue((core.root / core.manifest['modules'][module]).is_file())
        self.assertIn('goo_app/catalog', mounts[-1].manifest['modules'])

    def bag(self, name, **options):
        folder = self.root / 'mounts' / name
        folder.mkdir(parents=True)
        data = dict(version=1, name=name, modules={}, dependencies=[])
        data.update(options)
        (folder / 'mount.json').write_text(json.dumps(data))
        return folder

    def workspace(self):
        return dict(name='reader', route='/reader', entry=['gov', 'reader', 'workspace'],
                    receiver=dict(slot=['gov', 'reader', 'source'], initial=['lib']),
                    shell=dict(stylesheet='/reader/style.css'))

    def workspace_bag(self, **overrides):
        provider = self.bag('explorer', modules={'goo_workspace_mount': 'host.foil'})
        shutil.copy2(BAG / 'workspace_manifest.py', provider)
        options = dict(dependencies=['explorer'],
                       grove=[dict(root=['gov', 'reader'], files=['reader.grove'])],
                       assets={'/reader/style.css': 'style.css'}, workspaces=[self.workspace()])
        options.update(overrides)
        options['routes'] = options.get('routes', []) + [w['route'] for w in options['workspaces']] + list(options['assets'])
        for key in ('publish', 'install', 'http'):
            entry = 'routes' if key == 'http' else key
            options[key] = dict(module='goo_workspace_mount', entry=['goo_workspace_mount', entry])
        options['host'] = 'host.py'
        folder = self.bag('reader', **options)
        shutil.copy2(BAG.parent / 'goo-documentation/host.py', folder)
        return folder

    def test_workspace_routes_and_runtime_registration(self):
        bag = self.workspace_bag()
        selected = select(self.root, ['reader'])
        reader = selected[-1].manifest
        self.assertEqual(reader['routes'], ['/reader', '/reader/style.css'])
        self.assertEqual(reader['publish'], dict(module='goo_workspace_mount', entry=['goo_workspace_mount', 'publish']))
        self.assertEqual(reader['install'], dict(module='goo_workspace_mount', entry=['goo_workspace_mount', 'install']))
        self.assertNotIn('publish', selected[0].manifest)

    def test_workspace_schema_rejects_invalid_contracts(self):
        bag = self.workspace_bag()
        original = json.loads((bag / 'mount.json').read_text())
        mutations = [
            lambda w: w.update(unknown=True),
            lambda w: w.update(route='/reader/'),
            lambda w: w.update(entry=['lib', 'foreign']),
            lambda w: w.update(panes='read'),
            lambda w: w.update(panes=[w['entry']]),
            lambda w: w.update(panes=[['gov', 'foreign', 'workspace']]),
            lambda w: w.update(panes=[['gov', 'reader', 'compare']] * 2),
            lambda w: w['receiver'].update(slot=['sys', 'foreign']),
            lambda w: w['receiver'].update(admission='anything'),
            lambda w: w['receiver'].update(initial='/sys'),
            lambda w: w['receiver'].update(routeRoots=[]),
            lambda w: w['receiver'].update(routeRoots=[[]]),
            lambda w: w['receiver'].update(routeRoots=[['other']]),
            lambda w: w['shell'].update(stylesheet='/undeclared.css'),
            lambda w: w['shell'].update(navigation=[['invalid']]),
            lambda w: w['shell'].update(breadcrumbs='yes'),
        ]
        for mutate in mutations:
            data = json.loads(json.dumps(original)); mutate(data['workspaces'][0])
            (bag / 'mount.json').write_text(json.dumps(data))
            with self.subTest(data=data), self.assertRaisesRegex(ValueError, 'workspace'):
                select(self.root, ['reader'])

    def test_multiple_workspaces_and_optional_shell(self):
        first = self.workspace(); first.pop('shell')
        second = self.workspace()
        second.update(name='secondary', route='/secondary', entry=['gov', 'reader', 'secondary'])
        second['receiver'].update(initial=['sys'], admission='record')
        self.workspace_bag(workspaces=[first, second])
        selected = select(self.root, ['reader'])
        self.assertEqual(len(selected[-1].manifest['workspaces']), 2)

    def test_workspace_duplicate_receivers_and_route_collisions(self):
        bag = self.workspace_bag()
        original = json.loads((bag / 'mount.json').read_text())
        other = self.workspace(); other.update(name='other', route='/other')
        data = dict(original, workspaces=[self.workspace(), other])
        (bag / 'mount.json').write_text(json.dumps(data))
        with self.assertRaisesRegex(ValueError, 'two hosted receivers'):
            select(self.root, ['reader'])
        data = dict(original, routes=['/reader'])
        (bag / 'mount.json').write_text(json.dumps(data))
        with self.assertRaisesRegex(ValueError, 'must be declared'):
            select(self.root, ['reader'])

if __name__ == '__main__':
    unittest.main()

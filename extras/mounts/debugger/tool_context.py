"""Locate core tools and capture ordinary mounts for native debugger fixtures."""
from contextlib import ExitStack
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile

BAG = Path(__file__).resolve().parent
EXTRAS = BAG.parents[1]
CORE = Path(os.environ.get('SHRINE_CORE_ROOT', EXTRAS.parent)).resolve()
sys.path.insert(0, str(CORE / 'x'))
sys.path.insert(0, str(EXTRAS / 'x'))
from eden_mounts import Mount, prepare, select, runtime_specs, runtime_literal


def fixture_repository(declarations=False):
    """Capture production host preparation, then run Eden over those mount bags.

    Test code is one dependent mount. Seeds, scans, publication, activation,
    assets, and route registration use the same path as a real launch.
    """
    root = Path(tempfile.mkdtemp(prefix='shrine-debug-fixture-'))
    source = root / 'src'
    shutil.copytree(CORE / 'src', source)
    names = ['debugger', 'srs'] if declarations else ['debugger']
    captured = []
    with ExitStack() as cleanup:
        prepared = prepare(select(EXTRAS, names), root / 'hosts', False, cleanup,
                           {'node': '0x11', 'timeout': 1800})
        for mount, built, arguments, _ in prepared:
            folder = root / 'bags' / mount.name
            folder.mkdir(parents=True)
            for inputs in dict.fromkeys((mount.root, built)):
                for path in inputs.iterdir():
                    if path.is_file():
                        shutil.copyfile(path, folder / path.name)
            captured.append((Mount(mount.name, folder, mount.manifest), folder,
                             arguments, None))
    folder = root / 'bags' / 'debugger-tests'
    folder.mkdir()
    modules = {
        'tests/debug_http': BAG / 'test_debug_http.foil',
        'tests/journal_http': CORE / 'src/foil/tests/journal_http.foil',
        'tests/value_http': CORE / 'src/foil/tests/value_http.foil',
        'tests/physical_http': CORE / 'src/foil/tests/physical_http.foil',
    }
    for name in ('value_read', 'physical_read', 'journal_page', 'namespace'):
        modules['tests/' + name] = CORE / ('src/foil/tests/' + name + '.foil')
    modules['test_fixtures/namespace_fixture'] = CORE / 'src/foil/test_fixtures/namespace_fixture.foil'
    if declarations:
        modules.update({
            'tests/grove_debugger': BAG / 'test_grove_debugger.foil',
            'tests/web_debug': BAG / 'test_web_debug.foil',
            'tests/grove_backend': CORE / 'src/foil/tests/grove_backend.foil',
            'tests/eden_srs': EXTRAS / 'mounts/srs/test_eden_srs.foil',
        })
    bindings = {}
    for name, path in modules.items():
        leaf = name.replace('/', '_') + '.foil'
        shutil.copyfile(path, folder / leaf)
        bindings[name] = leaf
    manifest = dict(version=1, name='debugger-tests', dependencies=names,
                    modules=bindings, assets={}, grove=[])
    if declarations:
        shutil.copyfile(BAG / 'test_debugger.grove', folder / 'checks.grove')
        manifest['grove'] = [dict(root=['test', 'debugger'], files=['checks.grove'],
                                 prelude='tests/grove_debugger')]
    (folder / 'mount.json').write_text(json.dumps(manifest))
    captured.append((Mount('debugger-tests', folder, manifest), folder, [], None))
    specs = runtime_specs(captured, source)
    for mount, folder, _, _ in captured:
        shutil.copytree(folder, source / 'mounts' / mount.name, dirs_exist_ok=True)
    (source / 'reaver/debugger-fixture-specs.rvr').write_text(
        '(#bind std (#module std))\n(#import std)\n'
        + '(define specs ' + runtime_literal(specs) + ')\n(#export specs)\n')
    for path in BAG.glob('*.rvr'):
        shutil.copyfile(path, source / 'reaver' / path.name)
    return root

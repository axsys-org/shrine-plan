"""Run locally installed, hash-addressed Enki page recipes over a private pipe."""
import json
import os
from pathlib import Path
import re
import select
import struct
import subprocess
import sys
from operator import itemgetter
from time import monotonic

from prepared_workspace import WorkspaceError, check


ABI = 'goo-fixed-pitch-page-v1'
TEMPLATE_ABI = 'goo-fixed-pitch-template-v1'
REGISTRY = Path(__file__).resolve().parents[4] / '.check/petafab-recipes'


def published_recipe(description):
    spec = description.get('localRecipe')
    if spec is None:
        return None
    check(isinstance(spec, dict) and type(spec.get('version')) is int
          and isinstance(spec.get('abi'), str) and isinstance(spec.get('pin'), str)
          and re.fullmatch('[a-f0-9]{64}', spec['pin']), 'Invalid published local recipe')
    return spec['version'], spec['abi'], spec['pin']


def index_binding(operation):
    """Recognize the finite set of operations an indexed pane can bind locally."""
    match operation:
        case ['index']:
            return lambda index, top, width: index
        case ['top']:
            return lambda index, top, width: top
        case ['width']:
            return lambda index, top, width: width
        case ['formatIndex', base, str(prefix), str(suffix)] if type(base) is int and base >= 0:
            return lambda index, top, width: prefix + str(index + base) + suffix
    return None


class PreparedRowTemplate:
    """Bind typed values into an immutable prepared Goo row."""

    def __init__(self, spec):
        check(isinstance(spec, dict), 'Invalid prepared row template')
        self.slots = spec.get('slots')
        fragments = spec.get('fragments')
        check(type(self.slots) is int and self.slots >= 0 and isinstance(fragments, list),
              'Invalid prepared row template')
        indices = []
        chunks = []
        for fragment in fragments:
            if isinstance(fragment, str):
                chunks.append(fragment)
            else:
                check(type(fragment) is int and 1 <= fragment <= self.slots, 'Invalid template slot')
                indices.append(fragment - 1)
                # NaN cannot occur as a value in the publisher's JSON. Use the
                # decoder's non-JSON-token hook to mark whole values as we parse.
                chunks.append('NaN')
        pending = iter(indices)

        def read_slot(token):
            index = next(pending, None)
            check(token == 'NaN' and index is not None, 'Invalid prepared row template token')
            return itemgetter(index)

        row = json.loads(''.join(chunks), parse_constant=read_slot)
        check(isinstance(row, dict) and next(pending, None) is None, 'Expected a prepared row object with value slots')
        self._bind = self._compile(row) or (lambda values: row)
        self.geometry = None
        indexed = spec.get('indexed')
        if isinstance(indexed, dict) and isinstance(indexed.get('bindings'), list):
            bindings = [index_binding(op) for op in indexed['bindings']]
            if (len(bindings) == self.slots and all(bindings) and isinstance(indexed.get('revision'), str)
                    and type(indexed.get('pitch')) is int and indexed['pitch'] > 0
                    and type(indexed.get('overscan')) is int and indexed['overscan'] >= 0):
                self.geometry = (indexed['revision'], indexed['pitch'], indexed['overscan'])
                self.bindings = bindings

    @classmethod
    def _compile(cls, node):
        if callable(node):
            return node
        if not isinstance(node, (list, dict)):
            return None
        children = node.items() if isinstance(node, dict) else enumerate(node)
        dynamic = [(key, binder) for key, child in children if (binder := cls._compile(child)) is not None]
        if not dynamic:
            return None

        def bind(values):
            result = node.copy()
            for key, binder in dynamic:
                result[key] = binder(values)
            return result

        return bind

    def expand(self, page):
        check(isinstance(page, dict) and isinstance(page.get('rows'), list), 'Invalid prepared row bindings')
        rows = []
        for values in page['rows']:
            check(isinstance(values, list) and len(values) == self.slots, 'Wrong number of prepared row bindings')
            rows.append(self._bind(values))
        return dict(page, rows=rows)

    def indexed_page(self, count, width, height, offset, window):
        # The pane supplies its already-clamped bounds. Only the installed
        # pin can declare these bindings valid for this revision and geometry.
        if window is None or self.geometry != window[:3]:
            return None
        revision, pitch, _, first, end = window
        scalar_width = float(width)
        rows = []
        for index in range(first, end):
            top = index * pitch
            values = [binding(index, top, scalar_width) for binding in self.bindings]
            rows.append(self._bind(values))
        return dict(version=1, revision=revision, count=count, pitch=pitch, width=width,
                    height=height, offset=offset, first=first, end=end, rows=rows)


class LocalRecipe:
    def __init__(self, executable, digest, abi=ABI):
        self.executable, self.digest = executable, digest
        self.abi = abi
        self.template = None
        self.worker = None
        self.evaluator_calls = 0

    def close(self):
        self.template = None
        self._stop_worker()

    def _stop_worker(self):
        worker, self.worker = self.worker, None
        if worker is None:
            return
        if worker.poll() is None:
            worker.terminate()
            try:
                worker.wait(timeout=2)
            except subprocess.TimeoutExpired:
                worker.kill()
                worker.wait()
        worker.stdin.close()
        worker.stdout.close()

    def _ensure_worker(self):
        if self.worker is not None:
            return
        env = os.environ.copy()
        # A synchronous 2 MiB fault in Enki's heap can cost several refreshes.
        if sys.platform.startswith('linux'):
            env.setdefault('PL_HEAP_HUGE', '0')
        self.worker = subprocess.Popen([self.executable], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                       stderr=subprocess.DEVNULL, bufsize=0, env=env)
        check(self._read(4) == b'GPR1', 'Reinstall the local recipe for this page protocol')
        check(self._read(33) == bytes.fromhex(self.digest) + b'\x01',
              'Installed local recipe differs from the published pin')

    def _read(self, size):
        deadline = monotonic() + 30
        data = bytearray()
        while len(data) < size:
            stream = self.worker.stdout
            check(select.select([stream], [], [], max(0, deadline - monotonic()))[0],
                  'Local page recipe timed out')
            chunk = os.read(stream.fileno(), min(65536, size - len(data)))
            check(chunk, 'Local page recipe closed its output')
            data.extend(chunk)
        return data

    def _call(self, count, width, height, offset):
        self.evaluator_calls += 1
        self.worker.stdin.write(struct.pack('<4I', count, width, height, offset))
        size, = struct.unpack('<I', self._read(4))
        check(0 < size <= 8 << 20, 'Invalid local recipe page length')
        return json.loads(self._read(size))

    def page(self, count, width, height, offset, *, window=None):
        try:
            self.evaluator_calls = 0
            discover = self.abi == TEMPLATE_ABI and self.template is None
            if discover:
                self._ensure_worker()
                self.template = PreparedRowTemplate(self._call(0, 0, 0, 0))
            if self.template:
                indexed = self.template.indexed_page(count, width, height, offset, window)
                if indexed is not None:
                    if discover:
                        self._stop_worker()
                    return indexed
            self._ensure_worker()
            page = self._call(count, width, height, offset)
            return self.template.expand(page) if self.template and page is not None else page
        except (ValueError, OSError, struct.error) as error:
            self.close()
            if isinstance(error, WorkspaceError):
                raise
            raise WorkspaceError(f'Local page recipe failed: {error}') from error


class RecipeRegistry:
    def __init__(self):
        self.directory = Path(os.environ.get('PETAFAB_RECIPE_DIR', REGISTRY))
        self.providers = {}

    def resolve(self, publication):
        if publication is None:
            return None
        version, abi, digest = publication
        if version != 1 or abi not in (ABI, TEMPLATE_ABI):
            return None
        if publication not in self.providers:
            executable = self.directory / digest
            if not executable.is_file():
                return None
            self.providers[publication] = LocalRecipe(executable, digest, abi)
        return self.providers[publication]

    def close(self):
        self.retain(())

    def retain(self, active):
        for publication in self.providers.keys() - set(active):
            self.providers.pop(publication).close()

"""Compare a retained local Foil recipe with Eden and audit network access to the pane."""
import argparse
from contextlib import closing, contextmanager
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import sys
from threading import Thread
from urllib.error import HTTPError
from urllib.parse import urlencode, urlsplit
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from prepared_workspace import Workspace


class Audit:
    def __init__(self):
        self.offline = False
        self.requests = []

    def result(self):
        return dict(bootstrap=[r for r in self.requests if not r['blocked']],
                    blockedRequests=[r for r in self.requests if r['blocked']])


@contextmanager
def audited_origin(entry):
    """Serve the real entry and recipe, reject page fallbacks and all post-bootstrap GETs."""
    origin = urlsplit(entry)
    audit = Audit()

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            path = urlsplit(self.path)
            if path.netloc or path.scheme or not self.path.startswith('/') or self.path.startswith('//'):
                self.send_error(400)
                return
            blocked = audit.offline or path.path == origin.path.rstrip('/') + '/page'
            record = dict(path=self.path, blocked=blocked)
            audit.requests.append(record)
            if blocked:
                self.send_error(503, 'The retained recipe must serve this viewport offline')
                return
            url = origin._replace(path=path.path, query=path.query, fragment='').geturl()
            headers = {'Accept': self.headers.get('Accept', '*/*')}
            try:
                with urlopen(Request(url, headers=headers), timeout=90) as response:
                    body = response.read()
                    mime = response.headers.get('Content-Type', 'application/octet-stream')
                    record['bytes'] = len(body)
                    if path.path == origin.path and mime.startswith('application/json'):
                        entry = json.loads(body)
                        record['recipePin'] = entry.get('localRecipe', {}).get('pin')
                    self.send_response(response.status)
                    self.send_header('Content-Type', mime)
                    self.send_header('Content-Length', str(len(body)))
                    self.end_headers()
                    self.wfile.write(body)
            except HTTPError as e:
                self.send_error(e.code)

        def log_message(self, *args):
            pass

    with ThreadingHTTPServer(('127.0.0.1', 0), Handler) as proxy:
        thread = Thread(target=proxy.serve_forever, daemon=True)
        thread.start()
        try:
            yield f'http://127.0.0.1:{proxy.server_port}{origin.path}', audit
        finally:
            proxy.shutdown()
            thread.join()


def digest(value):
    canonical = json.dumps(value, sort_keys=True, separators=(',', ':'), ensure_ascii=False,
                           allow_nan=False).encode()
    return hashlib.sha256(canonical).hexdigest()


def viewports(count, pitch):
    middle = count // 2 * pitch
    end = count * pitch
    return [(616, 240, 0), (616, 240, 0), (616, 240, middle),
            (616, 240, middle + 24), (366, 173, middle + 17),
            (241, 48, 0), (1, 91, 8 * pitch + 4), (149, 73, middle + 9),
            (150, 73, middle + 9), (151, 73, middle + 9), (649, 67, 98 * pitch),
            (616, 240, end), (616, 0, end), (616, 240, 0)]


def oracle_page(parts, path, params, width, height, requested):
    query = dict(params, width=width, height=height, offset=requested)
    addr = parts._replace(path=path, query=urlencode(query), fragment='').geturl()
    with urlopen(Request(addr, headers={'Accept': 'application/json'}), timeout=90) as response:
        return json.load(response)


def snapshot(url, count):
    parts = urlsplit(url)
    addr = parts._replace(query=urlencode(dict(rows=count))).geturl()
    with urlopen(Request(addr, headers={'Accept': 'application/json'}), timeout=90) as response:
        entry = json.load(response)
    cases = []
    for width, height, offset in viewports(count, entry['pitch']):
        page = oracle_page(parts, entry['page'], entry['params'], width, height, offset)
        cases.append(dict(width=width, height=height, requested=offset, pageSHA256=digest(page)))
    return dict(count=count, recipePin=entry.get('localRecipe', {}).get('pin'), cases=cases)


def verify(url, count, require_indexed=False):
    parts = urlsplit(url)
    with (audited_origin(url) as (entry, audit),
          closing(Workspace(entry + '?' + urlencode({'rows': count}))) as workspace):
        pane = workspace.virtual
        pane.measuring = True
        # The first viewport also supports lazily loading the advertised pin.
        # Subsequent cases can only consult locally available data and code.
        cases = []
        for width, height, requested in viewports(count, pane.pitch):
            local = pane.page(width, height, requested)
            audit.offline = True
            metrics = pane.last_metrics
            evaluated = metrics['localRecipeNs'] > 0
            expected_evaluation = not metrics['cacheHit']
            if (metrics['pageSource'] != 'local-pin' or metrics['pageFetchNs'] != 0 or
                    metrics['edenPageRequests'] != 0 or not metrics['recipePin'] or
                    evaluated != expected_evaluation):
                raise ValueError(f'Expected a locally evaluated pin: {metrics}')
            if require_indexed and metrics['foilCalls'] != int(not cases):
                raise ValueError(f'Expected only the initial template discovery to call Foil: {metrics}')
            remote = oracle_page(parts, pane.path, pane.params, width, height, requested)
            compared = dict(version=1, revision=pane.revision, count=pane.count, pitch=pane.pitch,
                            width=width, height=local['height'], offset=local['offset'],
                            first=metrics['first'], end=metrics['end'], rows=local['rows'])
            if compared != remote:
                raise ValueError(f'Prepared geometry, row identities, bindings or metadata differ at '
                                 f'count={count}, width={width}, height={height}, offset={requested}')
            cases.append(dict(width=width, height=height, requested=requested, first=metrics['first'],
                              end=metrics['end'], cacheHit=metrics['cacheHit'], foilCalls=metrics['foilCalls'],
                              pageSHA256=digest(remote)))
        if not cases[1]['cacheHit'] or (count >= 100 and cases[-1]['cacheHit']):
            raise ValueError('Replay did not hit and evict the first page')
        if audit.result()['blockedRequests']:
            raise ValueError(f'Scrolling attempted to contact the origin: {audit.requests}')
        if audit.requests[0].get('recipePin') != pane.last_metrics['recipePin']:
            raise ValueError('Executed pin differs from the published recipe')
        return dict(count=count, recipePin=pane.last_metrics['recipePin'], cases=cases,
                    matchedFullPages=len(cases), **audit.result())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('url', help='published /virtual-ledger URL')
    parser.add_argument('report', type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--snapshot', action='store_true', help='save remote full-layout digests as a regression oracle')
    mode.add_argument('--compare-snapshot', type=Path, help='also require equivalence to a previous publisher')
    parser.add_argument('--require-indexed', action='store_true', help='allow just one Foil discovery per workspace')
    args = parser.parse_args()
    if args.snapshot and args.require_indexed:
        parser.error('--require-indexed checks the local provider and cannot be used with --snapshot')
    results = [snapshot(args.url, count) if args.snapshot else verify(args.url, count, args.require_indexed)
               for count in (0, 1, 100, 100000)]
    if args.compare_snapshot:
        baseline = json.loads(args.compare_snapshot.read_text())
        for expected, result in zip(baseline, results, strict=True):
            if expected['count'] != result['count']:
                raise ValueError('Reference counts differ')
            for case, observed in zip(expected['cases'], result['cases'], strict=True):
                if any(observed[k] != v for k, v in case.items()):
                    raise ValueError(f'Full-layout reference changed at {result["count"]}: {case}')
            result['comparedSnapshotPin'] = expected['recipePin']
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(results, indent=2) + '\n')
    print(f'{sum(len(r["cases"]) for r in results)} complete pages {"recorded" if args.snapshot else "verified"}.')

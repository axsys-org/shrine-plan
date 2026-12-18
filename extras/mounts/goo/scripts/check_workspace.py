"""Exercise the published Foil workspace through the renderer ABI with deterministic HTTP fixtures."""
from contextlib import contextmanager
from hashlib import sha256
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import tempfile
from threading import Thread
from urllib.parse import parse_qsl, urlsplit
from native_workspace import FONTS, WindowRejected, window

PROFILE = json.loads((FONTS / 'goo-profile.json').read_text())
FONT = sha256((FONTS / 'goo-Sans400.ttf').read_bytes()).hexdigest()
ENTRY = dict(version=1, id='ledger', revision='A', kind='fixed-pitch-pane', count=100000, pitch=48,
             height=240, overscan=2, initialOffset=0, page='/page')


def display(width, key, kind='input'):
    node = dict(id=key, parentId=None, kind=kind, lines=[],
                textStyle=dict(fontSHA256=FONT, fontSize=14, letterSpacing=0),
                paint=dict(version=1, units='css-px', colorSpace='srgb', foreground='#222222', corners={},
                           border=dict(color='#222222', width=0), background=dict(kind='none')),
                box=dict(x=0, y=0, width=width, height=30), semantics=dict(label=key, value=key, role='textbox'))
    return dict(nodes=[node], coordinates='absolute-css-px', profile=PROFILE, height=30,
                context=dict(width=width, textScale=1, direction='ltr'))


def page(width, height, offset, count=100000, revision='A'):
    offset = min(offset, max(0, count*48-height))
    first = max(0, offset//48-2) if height else offset//48
    end = min(count, (offset+height+47)//48+2) if height else first
    rows = []
    for i in range(first, end):
        key = f'row-{i}'
        rows.append(dict(index=i, top=i*48, key=key, display=display(width,key), inputs=[key]))
    return dict(version=1, revision=revision, count=count, pitch=48, width=width, height=height,
                offset=offset, first=first, end=end, rows=rows)


@contextmanager
def origin(entry, calls):
    class Handler(BaseHTTPRequestHandler):
        def respond(self, data):
            body = json.dumps(data).encode()
            self.send_response(200)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            path = urlsplit(self.path)
            if path.path == '/page':
                calls.append(path.query)
                return self.respond(page(**{k:int(v) for k,v in parse_qsl(path.query)}, revision=entry['revision']))
            if path.path == '/split':
                return self.respond(dict(version=1, target='/record', view='/form'))
            query = dict(parse_qsl(path.query))
            self.respond(dict(entry, count=int(query.get('rows',entry['count']))))

        def do_POST(self):
            args = dict(parse_qsl(self.rfile.read(int(self.headers['Content-Length'])).decode()))
            snap = dict(subject='/record', target='/object', life='1', expected='22', displayed='33', publication='44')
            header = display(int(args['width']), 'Heading', 'text')
            payload = dict(version=1, ok=True, snapshot=snap, profile=PROFILE, view='/form', context=header['context'])
            if 'node' in args:
                return self.respond(dict(payload, kind='native', display=header, controls=[]))
            children = [dict(entry,key=key) for key in ('left','right')]
            split = dict(kind='split',children=children)
            self.respond(dict(payload, kind='pane', description=[dict(kind='native',node='0'),split]))

        def log_message(self, *args):
            pass

    with ThreadingHTTPServer(('127.0.0.1',0), Handler) as server:
        thread = Thread(target=server.serve_forever,daemon=True)
        thread.start()
        try:
            yield f'http://127.0.0.1:{server.server_port}'
        finally:
            server.shutdown()
            thread.join()


def check():
    entry, calls = ENTRY.copy(), []
    with origin(entry, calls) as url, tempfile.TemporaryDirectory() as recipes:
        with window(url + '/split', trace=True, recipes=recipes) as send:
            first = send('viewport', width=1000, height=760)
            left, right = first['scrollPanes']
            assert [(p['x'],p['y'],p['w']) for p in (left,right)] == [(12,50,482),(506,50,482)]
            def field(frame, pane):
                return next(i for i in frame['items'] if i['pane']==pane['id'] and i['label']=='row-0')
            a,b = field(first,left),field(first,right)
            assert a['id'] != b['id'] and a['clip']==dict(x=12,y=50,w=482,h=48)
            scroll = lambda offset, **args: send('scroll',id=left['id'],offset=offset,focus=a['id'],**args)
            scroll(0,drafts={a['id']:'left draft', b['id']:'right draft'})
            for offset in range(240,1440,240):
                frame = scroll(offset)
                assert field(frame,right)['value']=='right draft'
            assert not any(i['id']==a['id'] for i in frame['items'])
            full = '😀'*16384
            frame = scroll(1200,drafts={a['id']:full})
            assert frame['draftsApplied']
            for bad in [full+'a', 'a\nb', '\r', '\0', 4]:
                frame = scroll(1200,drafts={a['id']:'partial', b['id']:bad})
                assert 'error' in frame and not frame['draftsApplied']
            restored=scroll(0)
            assert field(restored,left)['value']==full and field(restored,right)['value']=='right draft'
            assert len(calls)==8
        entry['localRecipe']=dict(version=1,abi='goo-fixed-pitch-template-v1',pin='ad'*32)
        with window(url, trace=True, recipes=recipes) as send:
            view=send('viewport',width=640,height=760)
            pane=view['panes'][0]['id']
            assert view['metrics'][0]['pageSource']=='eden'
            assert view['items'][0]['value']=='row-0'
            for pos, hit in ((240001,False),(240002,True),(2147483647,False)):
                m=send('scroll',id=pane,offset=pos)['metrics'][0]
                assert m['cacheHit']==hit and m['mounted']==(7 if pos>240002 else 10)
            assert m['end']==100000 and m['offset']==4799760
            entry['revision']='B'
            try:
                send('scroll',id=pane,offset=4800)
            except WindowRejected as exc:
                assert 'Virtual source replaced' in str(exc), str(exc)
            else:
                raise AssertionError('Stale publication retained')
        with window(url, recipes=recipes) as send:
            new=send('viewport',width=640,height=760)['panes'][0]['id']
            assert new!=pane and 'error' in send('input',id=a['id'],value='stale')
        # A missing installation falls back to HTTP. An invalid identity must fail closed.
        entry['localRecipe']['pin'] = '../untrusted'
        with window(url, recipes=recipes) as send:
            try:
                send('viewport',width=640,height=760)
            except WindowRejected as exc:
                assert 'Invalid recipe pin' in str(exc), str(exc)
            else:
                raise AssertionError('Malformed recipe pin accepted')
        print('Native workspace passed nested pane geometry, focus, 64 KiB draft, atomic edits, eviction and retirement.')


if __name__ == '__main__':
    check()

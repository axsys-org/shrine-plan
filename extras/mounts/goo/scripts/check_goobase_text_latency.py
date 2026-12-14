"""Observe typing, key repeat and text selection in both native GUIs on a private 240 Hz output."""
import argparse
from contextlib import contextmanager
import json
import math
from pathlib import Path
import statistics
import subprocess
import sys
import time

from check_virtual_pane import PACKAGE, Seat
from headless_wayland import prepared_viewport, private_seat, running, wait_for


TRIM = ['-bordercolor', 'white', '-border', '1', '-fuzz', '3%', '-trim']

def crop(source, rect, dest):
    geom = '{width}x{height}+{x}+{y}'.format(**rect)
    subprocess.run(['magick', source, '-crop', geom, '+repage', dest], check=True)


def specimen(full, rect, out, slug, side):
    path = out / f'{slug}-{side}.png'
    crop(full, rect, path)
    # A tight crop can have a border in its corner. Trim against the actual white canvas.
    geometry = subprocess.check_output(['magick', path, *TRIM, '-format', '%w %h %X %Y', '-write', 'info:',
                                        '+repage', out / f'{slug}-{side}-trim.png'], text=True)
    width, height, x, y = map(int, geometry.split())
    return dict(width=width, height=height, x=rect['x'] + x - 1, y=rect['y'] + y - 1)


@contextmanager
def reference(slug,env,seat,binary,out):
    with (out/f'{slug}-ref.log').open('w') as log, subprocess.Popen(
            [binary],env=env,stdin=subprocess.PIPE,stdout=log,stderr=log,text=True) as proc:
        proc.stdin.write(f'{slug} 746\n')
        proc.stdin.flush()
        def window():
            stack=[json.loads(seat.command('swaymsg','-rt','get_tree'))]
            while stack:
                win=stack.pop()
                if win.get('pid')==proc.pid and win.get('name','').endswith('| '+slug): return win
                stack.extend(win['nodes']+win['floating_nodes'])
        win=wait_for(window,proc,'reference window',30)
        seat.sway(f'[con_id={win["id"]}] fullscreen enable')
        time.sleep(.8)
        try:
            yield dict(x=0,y=0,width=1000,height=900)
        finally:
            proc.stdin.close()


@contextmanager
def gallery(slug, seat, args, out):
    trace = out / (slug+'-viewport.jsonl')
    command = [PACKAGE/'bin/petafab-gallery', '--trace-viewport', trace, '--page', 'base/'+slug,
               '--renderer', args.renderer.resolve()]
    if args.selection_cursor:
        command.extend(['--selection-cursor',args.selection_cursor])
    with running(command, seat.env, out/(slug+'-gallery.log')) as process:
        vp = prepared_viewport(trace, process, 1000)['contentViewport']
        yield dict(x=vp['x'], y=vp['y'], width=vp['w'], height=vp['h'])


def dist(samples):
    ordered = sorted(samples)
    return {'n': len(samples), 'p50Ms': round(statistics.median(ordered),3),
            'p95Ms': round(ordered[math.ceil(.95*len(ordered))-1],3)}


def presentation_replay(seat, out, slug, samples, coords, reference_trace=False):
    starts=json.loads(seat.command(seat.probe,'--edit-present-inputs',str(samples),*map(str,coords)))
    time.sleep(.3)
    def rows(kind):
        return [json.loads(line) for line in (out/f'{slug}-{kind}.jsonl').read_text().splitlines()]
    presented=rows('present')
    if not any(event.get('type')=='clock' and event.get('monotonic') is True for event in presented):
        raise AssertionError((slug,'presentation must use the same monotonic clock as input'))
    feedback={event['seq']:event for event in presented if 'seq' in event}
    frames=rows('dispatch')
    observations=[]
    event_stamp='paintNs' if reference_trace else 'dispatchNs'
    for idx,start in enumerate(starts):
        end=starts[idx+1] if idx+1<len(starts) else start+200_000_000
        action='Drag' if coords else 'Backspace' if idx%2 else 'TextInput'
        matches=[r for r in frames if r['key']==action and start<=r[event_stamp]<end]
        if len(matches)!=1:
            raise AssertionError((slug,idx,'expected one matching native dispatch',matches))
        r=matches[0]
        if reference_trace:
            before,after=r['before'],r['after']
            if coords:
                delta=(after[2]-after[1])-(before[2]-before[1])
                changed=before[0]==after[0] and (delta<0 if idx%2 else delta>0)
            else:
                expected=([1,1,1],[0,0,0]) if idx%2 else ([0,0,0],[1,1,1])
                changed=(before,after)==expected
            if not changed:
                raise AssertionError((slug,idx,'unexpected painted text or selection transition',r))
        f=feedback.get(r['seq'],{})
        if f.get('type')!='presented' or not r[event_stamp]<=f['presentNs']<end:
            raise AssertionError((slug,idx,'missing, discarded or overlapping presentation',r,f))
        observations.append(dict(inputNs=start,**r,presentNs=f['presentNs']))
    stages=[('inputNs','dispatchNs'),('dispatchNs','handledNs'),('handledNs','waitedNs'),
            ('waitedNs','acquiredNs'),('acquiredNs','encodedNs'),('encodedNs','presentNs'),('inputNs','presentNs')]
    if reference_trace:
        stages=[('inputNs','paintNs'),('paintNs','presentNs'),('inputNs','presentNs')]
        if (out/f'{slug}-probe.jsonl').exists():
            calls=rows('probe')
            for r in observations:
                interval=[c for c in calls if r['inputNs']<=c['entryNs']<=r['paintNs']]
                if not interval or interval[-1]['readEndNs']>r['paintNs']:
                    raise AssertionError((slug,'missing read for marked paint',r))
                r.update(probeEntryNs=interval[-1]['entryNs'],probeReadEndNs=interval[-1]['readEndNs'],
                         earlierReads=len(interval)-1,totalReadNs=sum(c['readEndNs']-c['entryNs'] for c in interval))
            stages += [('inputNs','probeEntryNs'),('probeEntryNs','probeReadEndNs')]
    (out/f'{slug}-matched.json').write_text(json.dumps(observations,indent=2)+'\n')
    return {f'{a[:-2]}_to_{b[:-2]}':dist([(r[b]-r[a])/1e6 for r in observations]) for a,b in stages}


def presentation_holds(seat,out,slug,count,reference_trace=False):
    holds=[]
    for _ in range(count):
        seat.key('-M','ctrl','a','-m','ctrl','-k','BackSpace')
        press,release=json.loads(seat.command(seat.probe,'--held-present-input','650'))
        seat.key('-M','ctrl','a','c','-m','ctrl')
        text=seat.command('wl-paste','--no-newline').decode()
        frames=[row for row in map(json.loads,(out/f'{slug}-dispatch.jsonl').read_text().splitlines())
                if row['key']=='TextInput' and press<=row['paintNs' if reference_trace else 'dispatchNs']<release+10_000_000]
        feedback={e['seq']:e for e in map(json.loads,(out/f'{slug}-present.jsonl').read_text().splitlines())
                  if e['type']=='presented'}
        if not frames or text!='w'*len(frames) or any(f['seq'] not in feedback for f in frames):
            raise AssertionError((slug,'held glyphs, frames and presentations must agree',len(text),len(frames)))
        times=[(feedback[f['seq']]['presentNs']-press)/1e6 for f in frames]
        holds.append(dict(pressNs=press,releaseNs=release,presentedMs=times,copiedGlyphs=len(text)))
    (out/f'{slug}-held-present.json').write_text(json.dumps(holds,indent=2)+'\n')
    return dict(held_first=dist([h['presentedMs'][0] for h in holds]),
                first_repeat_after_press=dist([h['presentedMs'][1] for h in holds]),
                repeat_interval=dist([b-a for h in holds for a,b in zip(h['presentedMs'][1:],h['presentedMs'][2:])]))


def run(args):
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    results = {}
    with private_seat('sway','swaymsg',240,out/'sway.log',isolate_bus=True,
                      compositor_library=args.compositor_trace, wlroots_library=args.wlroots_library) as env:
        seat = Seat(env,args.probe.resolve())
        seat.sway('output HEADLESS-1 mode --custom 1000x900@240Hz')
        if args.max_render_time is not None:
            seat.sway(f'output HEADLESS-1 max_render_time {args.max_render_time}')
        seat.sway('input * repeat_delay 250')
        seat.sway('input * repeat_rate 40')
        rate = json.loads(seat.command('swaymsg','-rt','get_outputs'))[0]['current_mode']
        if rate['refresh'] != 240000:
            raise RuntimeError(f'Unexpected output mode: {rate}')
        (out/'configuration.json').write_text(json.dumps(dict(
            output=rate, selectionCursor=args.selection_cursor or env.get('PETAFAB_SELECTION_CURSOR','system'),
            compositorTrace=bool(args.compositor_trace), privateWlroots=bool(args.wlroots_library),
            maxRenderTime=args.max_render_time, pairs=args.samples, pages=args.pages),indent=2)+'\n')
        for slug in args.pages:
            results[slug] = {}
            for side in args.sides:
                if args.present_library:
                    trace_name=slug if side=='goobase' else slug+'-reference'
                    if side=='reference' and args.audit_reference_probe:
                        env['PETAFAB_PROBE_COST']=str(out/f'{trace_name}-probe.jsonl')
                    else:
                        env.pop('PETAFAB_PROBE_COST',None)
                    env.update(PETAFAB_EDIT_TRACE=str(out/f'{trace_name}-dispatch.jsonl'),
                               PETAFAB_PRESENT_LIBRARY=str(args.present_library.resolve()),
                               PETAFAB_PRESENT_TRACE=str(out/f'{trace_name}-present.jsonl'))
                page='input' if slug=='input-selection' else slug
                ctx = (gallery(page,seat,args,out) if side=='goobase' else
                       reference(page,dict(env,WAYLAND_DEBUG='client') if args.audit_reference_commits else env,
                                 seat,args.reference.resolve(),out))
                with ctx as viewport:
                    time.sleep(.45)
                    path = out/f'{slug}-{side}-start.png'
                    seat.shot(path)
                    rect = specimen(path,viewport,out,slug,side)
                    x,y = rect['x'],rect['y']
                    def probe(*params):
                        return json.loads(seat.command(seat.probe,*map(str,params)))
                    selection_coords={'text-view':(x+19,y+53,85),'text-selection':(x+17,y+7,85),
                                      'input-selection':(x+10,y+34,85)}.get(slug)
                    if slug=='input-selection':
                        seat.click(x+28,y+34)
                        seat.key('-M','ctrl','a','-m','ctrl','abcdefghijklmnopqrstuvwx')
                    if args.present_library:
                        if not selection_coords:
                            seat.click(x+40,y+36)
                            seat.key('-M','ctrl','a','-m','ctrl','-k','BackSpace')
                        result=presentation_replay(seat,out,trace_name,args.samples,selection_coords or (),side=='reference')
                        if not selection_coords and args.holds:
                            result.update(presentation_holds(seat,out,trace_name,args.holds,side=='reference'))
                        if side=='reference' and args.audit_reference_commits:
                            frames=out/f'{trace_name}-dispatch.jsonl'
                            count=len(frames.read_text().splitlines())
                            verifier=Path(__file__).with_name('bench-gpui-input')/'check-present-commits.py'
                            audit=subprocess.check_output([sys.executable,verifier,out/f'{page}-ref.log',frames,str(count)])
                            (out/f'{trace_name}-commits.json').write_bytes(audit)
                    elif selection_coords:
                        raw = probe('--selection-motion',*selection_coords,args.samples)
                        result = {key: dist(values) for key,values in raw.items()}
                    else:
                        seat.click(x+40,y+36)
                        def clear():
                            seat.key('-M','ctrl','a','-m','ctrl','-k','BackSpace')
                        clear()
                        region = [x+4,y+22,min(204,rect['width']-10),min(24,rect['height']-22)]
                        raw = probe(*region,args.samples,4)
                        result = {key:dist([v/1000 for v in raw[key]['samples_us']]) for key in ('insert','backspace')}
                        held = []
                        for _ in range(args.holds):
                            clear()
                            sample = probe('--hold-text',*region,650)
                            seat.key('-M','ctrl','a','c','-m','ctrl')
                            copied = seat.command('wl-paste','--no-newline').decode()
                            if not copied or set(copied) != {'w'}:
                                raise AssertionError((slug,side,'held-key clipboard',copied))
                            sample['copiedGlyphs']=len(copied)
                            held.append(sample)
                        raw['holds']=held
                        if held:
                            result['held_first']=dist([s['changesMs'][0] for s in held])
                            result['first_repeat_after_press']=dist([s['changesMs'][1] for s in held if len(s['changesMs'])>=2])
                            result['repeat_interval']=dist([b-a for s in held for a,b in zip(s['changesMs'][1:],s['changesMs'][2:])])
                    if not args.present_library:
                        (out/f'{slug}-{side}-samples.json').write_text(json.dumps(raw,indent=2)+'\n')
                    results[slug][side]=result
                    print(slug,side,result,flush=True)
                    (out/'verified.json').write_text(json.dumps(dict(output=rate,repeat_delay_ms=250,repeat_rate_hz=40,
                        endpoint=('virtual input to matched surface presentation' if args.present_library else
                                  'virtual input to first matching region screencopy ready'),results=results),indent=2)+'\n')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('out',type=Path)
    parser.add_argument('--renderer',type=Path)
    parser.add_argument('--reference',type=Path)
    parser.add_argument('--probe',required=True,type=Path)
    parser.add_argument('--present-library',type=Path,help='time input to surface feedback with screencopy off during trials')
    parser.add_argument('--audit-reference-commits',action='store_true',
                        help='record upstream Wayland protocol requests for check-present-commits.py')
    parser.add_argument('--audit-reference-probe',action='store_true',
                        help='time every reference paint callback state read, including unchanged frames')
    parser.add_argument('--compositor-trace',type=Path,help='private Sway instrumentation library')
    parser.add_argument('--selection-cursor',choices=('system','surface'),help='Petafab text drag cursor mode')
    parser.add_argument('--wlroots-library',type=Path,help='optional private wlroots headless build')
    parser.add_argument('--max-render-time',type=int,choices=range(1,5),help='private Sway repaint budget in ms')
    parser.add_argument('--samples',type=int,default=64)
    parser.add_argument('--holds',type=int,default=5)
    parser.add_argument('--pages',nargs='+',default=['input','textarea','text-view','text-selection'],
                        choices=['input','input-selection','editor','textarea','text-view','text-selection'])
    parser.add_argument('--sides',nargs='+',default=['goobase','reference'],choices=['goobase','reference'])
    args=parser.parse_args()
    if 'reference' in args.sides and not args.reference:
        parser.error('--reference is required for the reference side')
    if 'goobase' in args.sides and not args.renderer:
        parser.error('--renderer is required for the Goobase side')
    if args.samples < 1 or args.holds < 0:
        parser.error("samples must be positive and holds must be nonnegative")
    run(args)

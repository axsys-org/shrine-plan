"""Measure single-step thumb motion during an uninterrupted native Wayland drag."""
import argparse
import json
import math
import os
import subprocess
import time
from collections import defaultdict
from pathlib import Path

from check_virtual_pane import PACKAGE, Seat
from headless_wayland import prepared_viewport, private_seat, running, wait_for


def distribution(values):
    ordered = sorted(values)
    return {key:round(ordered[math.ceil(len(ordered)*q)-1],3) for key,q in
            [('p50',.50),('p95',.95),('p99',.99)]} if ordered else {}


def analyze(raw):
    motions, frames = defaultdict(list), defaultdict(list)
    for line in raw.splitlines():
        kind, trial, *fields = line.split(',')
        (motions if kind=='motion' else frames)[int(trial)].append(tuple(map(int,fields)))
    delta, delivery, interval, capture_gaps = [], [], [], []
    missing = 0
    for seq, events in motions.items():
        if seq < 2: continue
        snapshots = frames[seq]
        capture_gaps.extend((b[0]-a[0])/1e6 for a,b in zip(snapshots,snapshots[1:]))
        interval.extend((b[0]-a[0])/1e6 for a,b in zip(events,events[1:]))
        for sent,target in events:
            match = next(((cap,ready) for cap,ready,position,error in snapshots
                          if cap>=sent and position==target and error==0),None)
            if match is None:
                missing+=1
            else:
                delta.append((match[0]-sent)/1e6)
                delivery.append((match[1]-sent)/1e6)
    return dict(observed=len(delta), unobserved=missing, motion_to_capture_ms=distribution(delta),
                motion_to_readback_ms=distribution(delivery), motion_interval_ms=distribution(interval),
                capture_interval_ms=distribution(capture_gaps), within_one_refresh=sum(d<=1000/240 for d in delta))


def presented(raw, trace, width=240):
    frames=sorted(tuple(map(int,row.split(','))) for row in trace.splitlines() if row.count(',')==3)
    states={}
    for row in raw.splitlines():
        kind, *fields=row.split(',')
        if kind=='calibrate':
            pos,start,end=map(int,fields)
            stable=[h for t,seq,h,cost in frames if start<=t<=end]
            if not stable:
                raise ValueError(f'No presented buffer for calibration {pos}')
            states[stable[-1]]=pos
    if len(states)!=11 or any(abs(x-(i+1)*width*100/12)>700 for x,i in states.items()):
        raise ValueError(f'Unexpected calibration thumb centers: {states}')
    def locate(center):
        nearest=min(states,key=lambda x:abs(x-center))
        return states[nearest] if abs(nearest-center)<=350 else None
    groups=defaultdict(list)
    for row in raw.splitlines():
        if row.startswith('motion,'):
            _,trial,sent,target=row.split(',')
            groups[int(trial)].append((int(sent),int(target)))
    delays=[]; costs=[]; intervals=[]; onset=[]; unseen=0; missed=[]
    for trial,events in groups.items():
        if trial<2: continue
        end=events[-1][0]+50_000_000
        observed=[(t,locate(h)) for t,seq,h,cost in frames if events[0][0]<=t<end]
        costs.extend(cost/1e6 for t,seq,h,cost in frames if events[0][0]<=t<end)
        intervals.extend((b[0]-a[0])/1e6 for a,b in zip(events,events[1:]))
        centers={i:x for x,i in states.items()}
        prior=[(t,h) for t,seq,h,cost in frames if events[0][0]-100_000_000<=t<end]
        for index,(sent,target) in enumerate(events):
            prev=target-(1 if events[-1][1]>events[0][1] else -1)
            previous=next((h for t,h in reversed(prior) if t<sent),None)
            if previous is not None and locate(previous)==prev:
                sign=1 if target>prev else -1
                until=events[index+1][0] if index+1<len(events) else end
                first=next((t for t,h in prior if sent<=t<until and h>=0 and
                            (h-centers[prev])*sign>150),None)
                if first is not None: onset.append((first-sent)/1e6)
            match=next((t for t,pos in observed if t>=sent and pos==target),None)
            if match is None:
                unseen+=1
                missed.append([trial,target])
            else:
                delays.append((match-sent)/1e6)
    return dict(observed=len(delays),unobserved=unseen,motion_to_present_ms=distribution(delays),
                within_one_refresh=sum(d<=1000/240 for d in delays),strip_read_ms=distribution(costs),
                motion_interval_ms=distribution(intervals),samples_ms=delays,missing=missed,onset_samples_ms=onset)


def fine_positions(raw,trace):
    frames=sorted(tuple(map(int,line.split(','))) for line in trace.splitlines() if line.count(',')==3)
    groups=defaultdict(list)
    for line in raw.splitlines():
        kind,trial,*fields=line.split(',')
        if kind=='fine': groups[int(trial)].append(tuple(map(int,fields)))
    gaps=[]; motion_count=changes=0
    for trial,motions in groups.items():
        if trial<2: continue
        motion_count+=len(motions)
        end=motions[-1][0]+40_000_000
        prev=None; last_change=None
        for stamp,seq,center,cost in frames:
            if stamp<motions[0][0]-25_000_000 or stamp>end or center<0: continue
            if prev is not None and stamp>=motions[0][0] and abs(prev-center)>150:
                changes+=1
                if last_change is not None: gaps.append((stamp-last_change)/1e6)
                last_change=stamp
            prev=center
    return dict(motions=motion_count, visible_changes=changes, time_between_thumb_changes_ms=distribution(gaps))


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('out',type=Path)
    p.add_argument('--probe',type=Path,required=True)
    p.add_argument('--kit',type=Path)
    p.add_argument('--sides',nargs='+',choices=('petafab','kit'),default=['petafab','kit'])
    p.add_argument('--sweeps',type=int,default=34)
    p.add_argument('--rounds',type=int,default=2)
    p.add_argument('--wlroots',type=Path)
    p.add_argument('--output-hook',type=Path)
    p.add_argument('--kit-first',action='store_true')
    p.add_argument('--fine-only',action='store_true',help='move one logical pixel per refresh throughout each sweep')
    args=p.parse_args()
    if 'kit' in args.sides and not args.kit: p.error('--kit is required for the Kit side')
    if args.fine_only and not args.output_hook: p.error('--fine-only needs --output-hook')
    out=args.out.resolve()
    out.mkdir(parents=True,exist_ok=False)
    results={}
    region=out/'thumb-region'
    if args.output_hook: os.environ['PETAFAB_THUMB_REGION']=str(region)
    with private_seat('sway','swaymsg',240,out/'sway.log',wlroots_library=args.wlroots,compositor_library=args.output_hook) as env:
        env['PETAFAB_FONT_DIR']=str(PACKAGE.parent/'explorer')
        seat=Seat(env,args.probe.resolve())
        for trial in range(args.rounds):
            for host in (('petafab','kit') if (trial%2==0) != args.kit_first else ('kit','petafab')):
                if host not in args.sides: continue
                prefix=f'{trial}-{host}'
                trace=out/(prefix+'.jsonl')
                cmd=([PACKAGE/'bin/petafab-gallery','--fullscreen','--page','base/slider','--trace-viewport',trace]
                     if host=='petafab' else [args.kit.resolve(),'slider'])
                with running(cmd,env,out/(prefix+'.log')) as proc:
                    def window_ready():
                        tree=seat.command('swaymsg','-rt','get_tree')
                        return (str(proc.pid).encode() in tree if host=='kit' else b'Goobase' in tree)
                    wait_for(window_ready,proc,'native window')
                    seat.sway('fullscreen enable')
                    time.sleep(.4)
                    x,y,width=12,31,240
                    if host=='petafab':
                        scene=prepared_viewport(trace,proc,640)
                        item=next(i for i in scene['items'] if i['kind']=='slider')
                        x,y,width=int(item['x']),round(item['y']+item['h']/2),int(item['w'])
                    tree=json.loads(seat.command('swaymsg','-rt','get_tree'))
                    pending=[tree]; devices=set()
                    while pending:
                        node=pending.pop()
                        if ((host=='petafab' and 'Goobase' in (node.get('name') or '')) or (host=='kit' and node.get('pid')==proc.pid)) and node.get('pid'):
                            for fd in Path(f"/proc/{node['pid']}/fd").iterdir():
                                try: target=os.readlink(fd)
                                except FileNotFoundError: continue
                                if target.startswith('/dev/dri/'): devices.add(target)
                            break
                        pending.extend(node['nodes']+node['floating_nodes'])
                    (out/(prefix+'-devices.json')).write_text(json.dumps(sorted(devices)))
                    seat.shot(out/(prefix+'.png'))
                    if host=='kit':
                        screenshot=out/(prefix+'.png')
                        pixels=subprocess.check_output(['magick',screenshot,'-alpha','off','-depth','8','gray:-'])
                        width=224; x=(640-width)//2
                        rows=[(sum(pixels[r*640+c]<235 for c in range(x,x+width)),r) for r in range(320,440)]
                        candidates=[r for n,r in rows if n>195]
                        if len(candidates)!=2: raise ValueError(f'Cannot locate 2px Base slider track: {candidates}')
                        y=max(candidates)
                    for hz in ((240,) if args.fine_only else (60,240)):
                        name=f'{prefix}-{hz}'
                        region.write_text(f'{x} {y-6} {width}')
                        mode='--thumb-fine' if args.fine_only else '--thumb-present' if args.output_hook else '--thumb'
                        raw=subprocess.check_output([args.probe.resolve(),mode,*map(str,(x,y,width,args.sweeps,hz))],env=env,text=True)
                        (out/(name+'.csv')).write_text(raw)
                        if args.output_hook:
                            phases=(out/'compositor-phases.txt').read_text()
                            results[name]=fine_positions(raw,phases) if args.fine_only else presented(raw,phases,width)
                        else:
                            results[name]=analyze(raw)
                        (out/'summary.json').write_text(json.dumps(results,indent=2)+'\n')
                        print(name,{k:v for k,v in results[name].items() if k not in ('samples_ms','missing','onset_samples_ms')},flush=True)

if __name__=='__main__':
    main()

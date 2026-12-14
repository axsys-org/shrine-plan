"""Join each changed selection's native timestamps, surface commit, and private Sway output."""
import argparse
from bisect import bisect_left
import json
from math import ceil
from pathlib import Path
from statistics import median


def read_events(path):
    events=[]
    for line in path.read_text().splitlines():
        stamp,kind,resource,arg=line.split()
        events.append((int(stamp),kind,int(resource),int(arg)))
    return events


def analyze(matched,events,stamps):
    rows=[]
    for frame in matched:
        start,end=frame['inputNs'],frame['presentNs']
        chunk=events[bisect_left(stamps,start):bisect_left(stamps,end+10_000_000)]
        def event(kind, *, after=start, resource=None, arg=None):
            return next(e for e in chunk if e[0]>=after and e[1]==kind and
                        (resource is None or e[2]==resource) and (arg is None or e[3]==arg))
        # The Wayland server logs the exact nanosecond component of this feedback.
        feedback=event('presented',arg=end%1_000_000_000)
        req=event('request',arg=feedback[2])
        attach=event('attach',after=req[0],resource=req[2])
        commit=event('commit',after=attach[0],resource=req[2])
        applied=event('applied',after=commit[0],resource=req[2])
        repaint=event('buildBegin',after=applied[0])
        if repaint[0]>end:
            raise ValueError(f'No matching repaint for sequence {frame["seq"]}')
        earlier=sum(t<applied[0] and k=='outputCommit' for t,k,_,_ in chunk)
        rows.append(dict(seq=frame['seq'],earlierOutputCommits=earlier,
                         encodeToCommit=(commit[0]-frame['encodedNs'])/1e6,
                         commitToApply=(applied[0]-commit[0])/1e6,
                         applyToRepaint=(repaint[0]-applied[0])/1e6,
                         repaintToPresent=(end-repaint[0])/1e6,
                         encodeToPresent=(end-frame['encodedNs'])/1e6,
                         inputToPresent=(end-start)/1e6))
    index=ceil(.95*len(rows))-1
    def stats(key):
        values=sorted(r[key] for r in rows)
        return dict(p50Ms=round(median(values),3),p95Ms=round(values[index],3))
    return dict(samples=len(rows),earlierCommitSamples=sum(r['earlierOutputCommits']>0 for r in rows),
                withinRefresh=sum(r['inputToPresent']<1000/240 for r in rows),
                stages={key:stats(key) for key in rows[0] if key not in ('seq','earlierOutputCommits')},
                atEncodeToPresentP95=sorted(rows,key=lambda r:r['encodeToPresent'])[index])


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path)
    out=parser.parse_args().directory
    events=read_events(out/'compositor-phases.txt')
    stamps=[e[0] for e in events]
    result={p.stem.removesuffix('-matched'):analyze(json.loads(p.read_text()),events,stamps)
            for p in sorted(out.glob('*-matched.json'))}
    if not result:
        raise SystemExit('No matched selection samples')
    (out/'phases.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2))

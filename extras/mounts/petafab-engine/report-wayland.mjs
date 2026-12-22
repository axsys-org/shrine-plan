// Join first appearances, not the nearest timestamp. A replaced frame has no latency.
import {readFileSync,writeFileSync} from 'node:fs';
import {join} from 'node:path';
const dir=process.argv[2],read=name=>readFileSync(join(dir,name),'utf8');
const [a,b]=JSON.parse(read('clock.json')),origin=(a+b)/2;
if(Math.abs(a-b)>0.25)throw Error('Unstable clock mapping');
const requests=JSON.parse(read('requests.json'));
// Wayland feedback is requested before the matching surface commit. Feedback
// IDs are reusable. Match the presented timestamp exactly to the output event.
const pending=new Map(),commits=new Map(),presentations=new Map();
for(const line of read('protocol.log').trim().split('\n')){
    const [kind,key,value]=line.split(' ');
    if(kind==='request') pending.set(key,value);
    if(kind==='commit'&&pending.has(key)){
        commits.set(pending.get(key),Number(value)/1e6-origin);
        pending.delete(key);
    }
    if(kind==='present' && commits.has(key)){
        presentations.set(value,commits.get(key));
        commits.delete(key);
    }
}
// Keep unclipped output stamps, even when Sway showed a transaction snapshot
// without forwarding presentation feedback to a live wl_surface.
const configs=new Map(),ack=[];
let q;
for(const line of read('protocol.log').trim().split('\n')){
    const [kind,k,v]=line.split(' ');
    if(kind==='size') q={width:Number(k),height:Number(v)};
    if(kind==='configure') configs.set(k,{...q,serial:k,configured:Number(v)/1e6-origin});
    if(kind==='ack_configure' && configs.has(k)) ack.push({...configs.get(k),ack:Number(v)/1e6-origin});
}
if(requests.window){
    const from=requests.window.writes[0].requested;
    const relevant=ack.filter(t=>t.configured>=from);
    console.log('Window configure',relevant.length,'acknowledgements,',
        relevant.filter(t=>t.ack-t.configured>150).length,'over 150 ms,',
        (read('sway.log').match(/Transaction .* timed out/g)||[]).length,'transaction timeouts');
    writeFileSync(join(dir,'configure.json'),JSON.stringify(relevant,null,2));
}
const output=read('output.csv').trim().split('\n').map(line=>{
    const [ns,seq,id,cost]=line.split(',').map(Number);
    return {committed:presentations.get(line.split(',')[0]),presented:ns/1e6-origin,seq,id,probe:cost/1e6};
}).sort((l,r)=>l.seq-r.seq);
const first=new Map();
for(const r of output) if(r.id>0 && !first.has(r.id))first.set(r.id,r);
const distribution=vals=>{
    if(!vals.length) return null;
    const sorted=vals.sort((a,b)=>a-b);
    return Object.fromEntries([50,95,99,100].map(p=>['p'+p,+sorted[Math.ceil(sorted.length*p/100)-1].toFixed(3)]));
};
const hz=samples=>+((samples.length-1)*1000/(samples.at(-1)-samples[0])).toFixed(2);
const summary={},rows=[];
for(const [profile,{frames,writes}] of Object.entries(requests)){
    const sent=new Map(frames.map(r=>[r.id,r]));
    if(sent.size!==frames.length) throw Error('Duplicate submit');
    const all=writes.map(w=>{
        const f=sent.get(w.id),o=first.get(w.id);
        if(f&&(w.width!==f.width||w.height!==f.height))throw Error('Wrong dimensions '+w.id);
        if(o&&(!f||o.presented<f.submitted-0.2))throw Error('Bad tag or clock '+w.id);
        return {profile,...w,...f,...o};
    });
    rows.push(...all);
    const shown=all.filter(r=>r.presented!==undefined);
    if(shown.length<2) throw Error('Missing output tags for '+profile);
    const linked=shown.filter(r=>r.committed!==undefined);
    if((profile!=='window'&&!linked.length)||linked.some(r=>r.committed<r.submitted-0.2||r.committed>r.presented))
        throw Error('Missing or invalid Wayland commit timing');
    const times=shown.map(r=>r.presented);
    const gaps=times.slice(1).map((t,i)=>t-times[i]);
    if(gaps.some(n=>n<=0))throw Error('Out of order frames');
    const stats={requests:writes.length,requestHz:hz(writes.map(r=>r.requested)),submitted:frames.length,presented:shown.length,
        neverSubmitted:writes.length-frames.length,replaced:frames.length-shown.length,submissionHz:hz(frames.map(r=>r.submitted)),
        presentationHz:hz(times),gapsOver1_5Refresh:gaps.filter(n=>n>6.25).length,
        underRefresh:shown.filter(r=>r.presented-r.requested<=1000/240).length,
        requestToSubmit:distribution(frames.map(f=>f.submitted-all[f.id-writes[0].id].requested)),
        handling:distribution(frames.map(f=>f.submitted-f.event)),
        feedbackMatches:linked.length,
        submitToCommit:distribution(linked.map(r=>r.committed-r.submitted)),
        commitToPresent:distribution(linked.map(r=>r.presented-r.committed)),
        submitToPresent:distribution(shown.map(r=>r.presented-r.submitted)),
        requestToPresent:distribution(shown.map(r=>r.presented-r.requested)),
        gaps:distribution(gaps),probe:distribution(shown.map(r=>r.probe))};
    summary[profile]=stats;console.log(profile,JSON.stringify(stats));
}
writeFileSync(join(dir,'summary.json'),JSON.stringify(summary,null,2));
writeFileSync(join(dir,'joined.json'),JSON.stringify(rows));

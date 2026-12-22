// Browser entry for the live viewer. The peer grant stays in watch.mjs.
import {openPlanProgram} from '/enki.mjs';
import {mount} from './host.mjs';
import {attach} from '/feed.mjs';

const authorization='Bearer '+location.hash.slice(1);
history.replaceState(null,'',location.pathname);
async function profile(cursor) {
    const headers={authorization};
    if(cursor!==undefined) headers['x-cursor']=cursor;
    const res=await fetch('/profile',{method:'POST',headers,redirect:'error'});
    if(!res.ok) throw Error('Profiler HTTP '+res.status);
    return res.json();
}
const bytes=path=>fetch(path).then(res=>res.arrayBuffer());
const [owner,wasm,pin]=await Promise.all([profile(),bytes('wisp.wasm'),bytes('site.pin.json')]);
const feed=attach(await openPlanProgram({wasm,pin}),owner);
const [back,canvas]=document.querySelectorAll('canvas');
let pending=false,delay=40;
const host=await mount({program:feed.program,back,canvas,mirror:document.querySelector('aside'),
    assets:new URL('assets/',document.baseURI),observer:{reply:schedule}});
// The host emits a reply on resume, including after a hidden tab is restored.
function schedule() {
    if(pending || feed.idle || document.hidden) return;
    pending=true;
    setTimeout(poll,delay);
}
async function poll() {
    if(!feed.idle && !document.hidden) {
        const packet=await profile(feed.cursor).catch(()=>({status:410}));
        if(packet.status!==429 && packet.status!==504 && feed.receive(packet)) {
            host.send({op:'profile'});
            delay=40;
        } else delay=Math.min(180,delay+20);
    }
    pending=false;
    schedule();
}

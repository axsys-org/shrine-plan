// Read one existing Eden profile through its local grant. Never invoke
// an application control or switch windows after a disconnect.
import {readFile} from 'node:fs/promises';
import {setTimeout as sleep} from 'node:timers/promises';
import {resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import {openWindow} from '../petafab-engine/sdl/host.mjs';
import {openPlanProgram} from '../petafab-engine/enki.mjs';
import {attach} from './feed.mjs';

const [dir,name]=process.argv.slice(2);
if(!dir || !name || !process.env.EDEN_PEER_FILE)
    throw Error('Use EDEN_PEER_FILE=... watch SESSION');
const [port,secret]=(await readFile(process.env.EDEN_PEER_FILE,'utf8')).trim().split('\n');
if(!/^\d{1,5}$/.test(port)||!(/^[a-f0-9]{64}$/.test(secret))) throw Error('Invalid Eden grant');
async function request(route,data) {
    const res=await fetch('http://127.0.0.1:'+port+'/_live/'+route,{
        method:'POST',headers:{authorization:'Bearer '+secret},
        body:JSON.stringify(data),redirect:'error',signal:AbortSignal.timeout(5700)
    });
    if(!res.ok) throw Error('Eden peer HTTP '+res.status);
    return res.json();
}
const matches=(await request('ports',{})).filter(p=>[p.entry,p.session,'#'+p.session.slice(0,8)].includes(name));
if(matches.length!==1 || !matches[0].profiling) throw Error('Expected one window with PETAFAB_PROFILE=1');
const owner=matches[0],root=new URL('../petafab-engine/',import.meta.url);
const feed=attach(await openPlanProgram({
    pin:await readFile(resolve(dir,'site.pin.json')), wasm:await readFile(new URL('wisp.wasm',root))
}),owner);
const win=await openWindow({program:feed.program,width:1040,height:680,
    assets:fileURLToPath(new URL('assets/',root)),driver:resolve(dir,'goo-sdl.node')});
let packet,reading=false,next=0,delay=40;
async function poll() {
    reading=true;
    try {
        packet=await request('send',{session:owner.session,method:'profile',args:[true,feed.cursor]});
    } catch(error) {
        console.warn('Profiler disconnected',error.message);
        packet={status:410};
    } finally { reading=false; }
}
try {
    win.frame();
    while(win.pump(false)) {
        if(packet) {
            const reply=packet;
            packet=undefined;
            if(reply.status!==504 && reply.status!==429 && feed.receive(reply)) {
                win.send({op:'profile'});
                win.frame();
                delay=40;
            } else delay=Math.min(180,delay+20);
        }
        if(!reading && !feed.idle && !win.suspended && performance.now()>=next) {
            next=performance.now()+delay;
            void poll();
        }
        await sleep(7);
    }
} finally { win.close(); }

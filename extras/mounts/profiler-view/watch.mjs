// Read one existing Eden profile through its local grant. Never invoke
// an application control or switch windows after a disconnect.
import {randomBytes} from 'node:crypto';
import {createServer} from 'node:http';
import {readFile} from 'node:fs/promises';
import {resolve} from 'node:path';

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
const {session,entry,pin}=matches[0];
const token=randomBytes(32).toString('hex');

// Expose exactly one viewer, even if the build directory contains other
// captures, native libraries or a peer file. No grant is added to the pin.
const engine=new URL('../petafab-engine/',import.meta.url);
const {assets}=JSON.parse(await readFile(new URL('mount.json',engine)));
const files=new Map(Object.entries(assets).map(([route,file])=>
    [route.slice('/petafab-engine'.length),new URL(file,engine)]));
files.set('/site.pin.json',resolve(dir,'site.pin.json'));
files.set('/engine/browser/boot.mjs',new URL('viewer.mjs',import.meta.url));
files.set('/feed.mjs',new URL('feed.mjs',import.meta.url));
const types={mjs:'text/javascript',json:'application/json',wasm:'application/wasm',txt:'text/plain'};
const server=createServer(async(req,res)=>{
    const end=status=>res.writeHead(status).end();
    res.setHeader('Cache-Control','no-store');
    res.setHeader('X-Frame-Options','DENY');
    if(req.headers.host!==host) return end(403);
    if(req.url==='/profile') {
        if(req.method!=='POST'||req.headers.origin!=='http://'+host||
            req.headers.authorization!=='Bearer '+token) return end(403);
        const cursor=req.headers['x-cursor'];
        res.setHeader('Content-Type','application/json');
        if(cursor===undefined) return res.end(JSON.stringify({entry,pin}));
        if(!/^\d+$/.test(cursor)||!Number.isSafeInteger(+cursor)) return end(400);
        const packet=await request('send',{session,method:'profile',args:[true,+cursor]}).catch(()=>({status:410}));
        return res.end(JSON.stringify(packet));
    }
    if(req.method!=='GET'||!files.has(req.url)) return end(404);
    const file=await readFile(files.get(req.url)).catch(()=>null);
    if(!file) return end(404);
    res.writeHead(200,{'Content-Type':types[req.url.split('.').at(-1)]??'text/html'});
    res.end(file);
});
server.listen(0,'127.0.0.1');
await new Promise(resolve=>server.once('listening',resolve));
const host='127.0.0.1:'+server.address().port;
console.log('Open http://'+host+'/#'+token);

// Same loopback HTTP listener as the preview. The terminal can enumerate and
// address ports. Each page can register a port and reply to requests for it.
import {randomBytes} from 'node:crypto';
import {writeFile} from 'node:fs/promises';

const nonce=()=>randomBytes(32).toString('hex');
const limit=1<<20;
export async function openPeer(file,port) {
    const client=nonce(),page=nonce(),ports=new Map();
    await writeFile(file,port+'\n'+client,{mode:0o600,flag:'wx'});
    const origin='http://127.0.0.1:'+port;
    async function handle(req,res) {
        res.setHeader('Cache-Control','no-store');
        const end=status=>res.writeHead(status).end();
        const send=body=>{
            const text=JSON.stringify(body);
            res.writeHead(200,{'Content-Type':'application/json','Content-Length':Buffer.byteLength(text)});
            res.end(text);
        };
        const route=req.url.slice('/_live/'.length);
        const terminal=route==='ports'||route==='send';
        if(req.method!=='POST'||'http://'+req.headers.host!==origin||
            req.headers.origin!==(terminal?undefined:origin)||
            req.headers.authorization!=='Bearer '+(terminal?client:page)) return end(403);
        if(route==='ports') return send(Array.from(ports.values(),p=>p.info));

        let length=0;
        const chunks=[];
        for await (const chunk of req) {
            if((length+=chunk.length)>limit) return end(413);
            chunks.push(chunk);
        }
        let data;
        try {data=JSON.parse(Buffer.concat(chunks).toString());} catch {return end(400);}
        if(!data || typeof data.session!=='string'||!/^[a-zA-Z0-9_-]{1,256}$/.test(data.session)) return end(400);
        const {session}=data;
        const peer=ports.get(session);
        if(route==='register'){
            if(peer) return end(409);
            if(ports.size>=16) return end(429);
            if(length>4096) return end(413);
            const pending=new Map();
            ports.set(session,{info:data,pending,stream:res});
            res.once('close',()=>{
                ports.delete(session);
                for(const finish of pending.values()) finish({status:410});
            });
            res.writeHead(200,{'Content-Type':'application/x-ndjson'});
            return res.write('\n');
        }
        if(route==='reply'){
            const complete=peer?.pending.get(data.id);
            if(!complete) return end(410);
            complete(data.result??{status:502});
            return end(204);
        }
        if(route!=='send') return end(404);
        if(!peer) return send({status:410});
        if(peer.pending.size>=16) return send({status:429});
        const id=nonce();
        const release=()=>{
            clearTimeout(timer);
            peer.pending.delete(id);
        };
        const finish=result=>{release();send(result);};
        const timer=setTimeout(()=>finish({status:504}),5000);
        res.once('close',release);
        peer.pending.set(id,finish);
        peer.stream.write(JSON.stringify({id,request:data,expires:Date.now()+4500})+'\n');
    }
    return {fragment:'#live='+page,handle};
}

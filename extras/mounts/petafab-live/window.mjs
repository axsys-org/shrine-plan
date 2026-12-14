// Both native and browser previews expose only the developer capability.
export function answer(app,{request:{method,args},expires}) {
    if(Date.now()>=expires) return {status:504};
    if(typeof method!=='string'||!Object.hasOwn(app,method)||
       typeof app[method]!=='function'||!Array.isArray(args)) return {status:400};
    return app[method](...args);
}

export async function attach(url,{session,entry,pin},deliver,ready) {
    const {origin,hash}=new URL(url);
    const key=new URLSearchParams(hash.slice(1)).get('live');
    if(!/^http:\/\/127\.0\.0\.1:\d+$/.test(origin)||!key) throw Error('Invalid live preview address');
    const post=(route,body)=>fetch(origin+'/_live/'+route,{
        method:'POST',credentials:'omit',redirect:'error',cache:'no-store',
        headers:{Origin:origin,Authorization:'Bearer '+key,'Content-Type':'application/json'},
        body:JSON.stringify({session,...body})
    });
    const channel=await post('register',{entry,pin});
    if(!channel.ok) throw Error('Live registration failed: '+channel.status);
    ready?.();
    let buffer='';
    try {
        for await(const chunk of channel.body.pipeThrough(new TextDecoderStream())) {
            const lines=(buffer+chunk).split('\n');
            buffer=lines.pop();
            for(const line of lines) if(line) {
                const packet=JSON.parse(line);
                let result;
                try {result=await deliver(packet);} catch {result={status:500};}
                await post('reply',{id:packet.id,result});
            }
        }
    } catch(error) {
        // Fetch rejects with TypeError if the preview closes mid-stream.
        if(!(error instanceof TypeError)) throw error;
    }
}

if(typeof window!=='undefined' && location.hash.startsWith('#live=')) {
    const url=location.href;
    history.replaceState(null,'',location.pathname+location.search);
    const app=window.petafab || await new Promise(resolve=>{
        window.addEventListener('petafab:ready',()=>resolve(window.petafab),{once:true});
    });
    await attach(url,await app.describe(),packet=>answer(app,packet));
}

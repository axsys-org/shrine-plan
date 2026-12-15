import {loadGalleryImages} from '../atlas.js';
import {bindFilter,openRecords} from './enki.mjs';
import {openWebScene, separatePanes} from './prepared-scene.mjs';

async function asset(name) {
    const response=await fetch(new URL(name,import.meta.url));
    if (!response.ok) throw new Error('Could not load '+name+' ('+response.status+')');
    // Immutable blobs can cross the worker boundary without detaching our
    // only copy. A blocked module can still boot locally, even offline.
    return response.blob();
}
async function assets(story) {
    const [wasm,pin]=await Promise.all([asset('./wisp.wasm'),asset('./gallery.p6'),story==='catalog'?loadGalleryImages():null]);
    return {wasm,pin,story,page:new URL(location.href).searchParams.get('page'),
        notifications:typeof Notification==='function' && Notification.permission!=='denied'};
}
// Synchronous scene access is useful to tools inspecting a prepared view.
export async function openFoilScene(story='catalog') {
    return openWebScene(await assets(story));
}

// Worker support is a property of this page and its policy. Only retry
// before handing out a session. Replaying edits into a new session is unsafe.
export async function openGallery(story='catalog',observer) {
    // Load the module in parallel with the assets, then time only the worker.
    const loading=assets(story).then(source=>({...source,display:true}));
    let unavailable;
    if (typeof Worker==='function') {
        try { return await openWorker(loading,observer); }
        catch (error) { unavailable=error; }
    }
    const source=await loading;
    if (unavailable) console.warn('Enki worker unavailable, using the main thread.',unavailable);
    return {...await openWebScene(source,observer),execution:'main'};
}

async function openWorker(loading,observer) {
    const worker=new Worker(new URL('./gallery-worker.mjs',import.meta.url),{type:'module',name:'Goobase Foil'});
    const pending=new Map();
    let sequence=0,closed,filter,records,query,geometry;
    const prior=new Map();
    function close(error=new Error('Gallery closed')) {
        if (closed) return;
        closed=error;
        worker.terminate();
        for (const job of pending.values()) job.reject(error);
        pending.clear();
    }
    worker.onerror=e=>{
        e.preventDefault();
        close(new Error(e.message || 'Gallery worker failed'));
    };
    worker.onmessageerror=()=>close(new Error('Invalid gallery worker response'));
    worker.onmessage=({data:{seq,error,value,model,bank,work}})=>{
        const job=pending.get(seq);
        if (!job) return;
        pending.delete(seq);
        if(work) observer?.worker?.(work,job.start);
        if (error) job.reject(new Error(error));
        else {
            try {
                if (bank) records=openRecords(bank,geometry);
                if (model && seq===sequence) {
                    filter=bindFilter(model,records);
                    query=(value.reply??value).items.find(n=>n.id===filter.field).value;
                }
                job.resolve(value);
            } catch (e) {job.reject(e);}
        }
    };
    function request(op,arg,prior) {
        if (closed) return Promise.reject(closed);
        return new Promise((resolve,reject)=>{
            const seq=++sequence;
            pending.set(seq,{resolve,reject,start:observer?performance.now():0});
            try { worker.postMessage({seq,op,arg,prior}); }
            catch(error) { pending.delete(seq); reject(error); }
        });
    }
    let deadline;
    try {
        const source=await loading;
        deadline=setTimeout(()=>close(new Error('Enki worker startup timed out')),10000);
        const {module,bindings}=await request('open',{...source,profile:!!observer});
        geometry={bindings,...new WebAssembly.Instance(module).exports};
    } catch(error) {close(error);throw error;}
    finally {clearTimeout(deadline);}
    function flush(op,arg) {
        const result=request(op,arg,prior.size?[...prior.values()]:undefined);
        // Inspecting a projected query must preserve the fast input path.
        if(op!=='describe') filter=undefined;
        prior.clear();
        return result;
    }
    return {
        execution:'worker',geometry,
        describe:()=>flush('describe'),
        invoke:(ticket,value)=>flush('invoke',{ticket,value}),
        inspectPin:(path,start)=>request('pin',{path,start}),
        dispatch(event) {
            // Typing and absolute wheel positions share the Foil projection.
            // Replay both before invoking a newly visible control on the worker.
            if (!closed && filter) {
                if (event.type==='input' && event.id===filter.field && typeof event.value==='string') {
                    query=event.value;
                    prior.clear();
                    prior.set(event.type,event);
                    return Promise.resolve(separatePanes(filter.apply(query)));
                }
                if(event.type==='scroll' && event.id===filter.pane && Number.isFinite(event.offset)) {
                    prior.set(event.type,event);
                    return Promise.resolve(separatePanes(filter.apply(query,Math.round(event.offset))));
                }
            }
            return flush('event',event);
        },
        async *fileChunks(file) {
            let read=0;
            while (read<file.chunks) {
                const parts=await request('read',file.exportId);
                if (!parts.length) throw Error('Incomplete gallery export');
                read+=parts.length;
                yield* parts;
            }
        },
        closeExport:file=>request('close-export',file.exportId),
        close
    };
}

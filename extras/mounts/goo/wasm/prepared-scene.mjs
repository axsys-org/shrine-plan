import {openGalleryRuntime} from './enki.mjs';
import {createReflection} from './core.mjs';
import {createScrollProjection,geometry} from './scroll-scene.mjs';

function eventValue(event) {
    switch (event.type) {
        case 'input': return typeof event.value==='string'?event.value:undefined;
        case 'key': return event.shift && typeof event.key==='string' && !event.key.startsWith('Shift+') ? 'Shift+'+event.key : event.key;
        case 'window-key': return event.key;
        case 'combo': return event.action;
        case 'hover': return String(event.inside);
        case 'scroll': return Number.isFinite(event.offset)?String(Math.round(event.offset)):undefined;
        case 'drag': return JSON.stringify({...event,timeMs:event.timeMs??Math.round(performance.now())});
        case 'activate-token': case 'paste-image': case 'atomic-activate': case 'pasteImage': case 'editor-fold': case 'document-edit': case 'document-scroll': case 'document-copy':
        case 'contextMenu': case 'editor-selection': return JSON.stringify(event);
        case 'activate': case 'focus': case 'input-focus': case 'dismiss': return '';
    }
}
function separatePanes(result) {
    if (result.items.some(item=>item.kind==='scroll-pane')) {
        const panes=result.items.filter(item=>item.kind==='scroll-pane');
        result={...result,items:result.items.filter(item=>item.kind!=='scroll-pane'),scrollPanes:[...(result.scrollPanes || []),...panes]};
    }
    return result;
}
export function createPreparedScene(runtime,{platform='native',notifications=false}={}) {
    let viewport = {width:800,height:600};
    let source,scene,bindings,body,offset=0;
    let reducedMotion=false;
    const capabilities=new Map();
    function deviceSample() {
        const now=new Date();
        const local=new Date(+now-now.getTimezoneOffset()*60000).toISOString().slice(0,19);
        return [platform,!!notifications,local,reducedMotion].join('|');
    }
    const tickStart=performance.now();
    const input=geometry(runtime.project);
    const scrollScene=createScrollProjection(input);
    // Resolve against the projected bindings: modal scope, clips, enabled
    // state and visible bindings must match the scene the user is operating.
    const reflection=createReflection(runtime.stage?.query,()=>{
        if(!scene) return null;
        const controls=[],parts=new Map();
        const visible=({clip,x,y,w,h})=>
            Math.max(x,0,clip?.x??0)<Math.min(x+w,viewport.width,clip?clip.x+clip.w:Infinity) &&
            Math.max(y,0,clip?.y??0)<Math.min(y+h,viewport.height,clip?clip.y+clip.h:Infinity);
        for(const item of scene.items) {
            if(!item.partOf || !visible(item)) continue;
            if(!parts.has(item.partOf)) parts.set(item.partOf,[]);
            parts.get(item.partOf).push({id:item.id,name:item.part});
        }
        for(const item of bindings.values()){
            if(!item.action || !visible(item)) continue;
            controls.push(parts.has(item.id)?{...item,parts:parts.get(item.id)}:item);
        }
        return {pin:runtime.pin,entry:runtime.stage?.entry,protocol:runtime.stage?.manifest.protocol,
            dependencies:runtime.dependencies?.(),projection:runtime.dependencies?.('projection'),
            ...viewport,page:scene.page,title:scene.title,focus:scene.focusTarget,controls};
    },(id,type,value)=>dispatch({type,id,value}));
    function project() {
        ({scene,offset,body}=scrollScene(source,offset));
        const active=new Map();
        const panes=scene.scrollPanes || [];
        const modal=scene.items.some(item=>item.modal);
        function bind(item,pane) {
            if (item===body || !input.binds(item.enabled!==false,!!item.action,!!item.observeHover || item.interaction==='hover',
                pane,modal,!!item.modal,item.interaction===input.dismiss)) return;
            if (!item.id || !item.bindingId || active.has(item.id))
                throw new Error('Missing or ambiguous input binding for '+item.id);
            active.set(item.id,item);
        }
        for (const item of scene.items) bind(item,false);
        for (const pane of panes) bind(pane,true);
        bindings=active;
        reflection.advance();
    }
    // A retainValue binding promises that its own value is the only
    // observable change. Fold the latest value into Foil before a dependent
    // event. Reflection reads the projected item immediately.
    const dirty=new Set();
    function prepare(next,op,id,value) {
        if(op==='input'&&source&&runtime.commitValue){
            const index=source.items.findIndex(n=>n.bindingId===id&&n.retainValue);
            if(index>=0){
                const items=source.items.slice();
                items[index]={...items[index],value};
                dirty.add(index);
                source={...source,items};
                project();
                return;
            }
        }
        for(const index of dirty){
            const {bindingId,value}=source.items[index];
            runtime.commitValue(bindingId,value);
        }
        dirty.clear();
        let result=runtime.prepare(next,op,id,value);
        if (result.page!==source?.page) capabilities.clear();
        // This host has no live indexed viewport or actor observer. Image
        // previews and ordinary device samples cannot fulfill those contracts.
        for (let n=0; n<2 && result.capability; ++n) {
            const {contract,binding,kind}=result.capability;
            if (!contract) { result=runtime.prepare(next,'device','',deviceSample()); break; }
            if (capabilities.get(binding)?.contract!==contract) {
                const plan=runtime.project(runtime.stage.state.token,'providers',contract,'','','');
                capabilities.set(binding,{...plan,binding,status:'missing'});
            }
            result=runtime.prepare(next,kind==='mesh'?'geometry':kind,binding,'unavailable');
        }
        result=separatePanes(result);
        if (result.page!==source?.page) offset=0;
        viewport=next;
        source=result;
        project();
    }
    function dispatch(event) {
        if (source?.once) {
            const {once,...retained}=source;
            for(const key of once) delete retained[key];
            source=retained;
            project();
        }
        if (event.type==='viewport') {
            const dimension=(n,previous)=>Number.isFinite(n)?Math.max(1,Math.round(n)):previous;
            const width=dimension(event.width,viewport.width), height=dimension(event.height,viewport.height);
            if (!scene || width!==viewport.width || height!==viewport.height) prepare({width,height});
        } else {
            if (!scene) prepare(viewport);
            if (event.type==='scroll' && body && event.id===body.id && Number.isFinite(event.offset)) {
                offset=event.offset;
                project();
            } else if (event.type==='tick' && (source.tick || source.wakeAfterMs)) {
                prepare(viewport,'tick','',String(Math.round(performance.now()-tickStart)));
            } else if (((event.type==='windowState' || event.type==='windowCloseRequested') && source.windowChrome)
                    || (event.type==='motionPreference' && source.watchMotionPreference)
                    || (event.type==='audioLevel' && source.captureAudioLevel)) {
                if(event.type==='motionPreference') reducedMotion=!!event.reduced;
                prepare(viewport,event.type,'',JSON.stringify(event));
            } else if (event.type==='window-key' && source.windowKeys?.includes(event.key)) {
                prepare(viewport,event.type,'',event.key);
            } else if (bindings.has(event.id)) {
                const item=bindings.get(event.id);
                if (event.type==='focus' && !item.notifyTabFocus) return scene;
                if (event.type==='hover' && !item.observeHover && item.interaction!=='hover') return scene;
                const detail=event.type==='input' && item.detailedInput && Number.isFinite(event.editBegin) && Number.isFinite(event.editEnd);
                const motion=item.reflectedInput && event.type==='drag'
                    ? {...event,x:item.w-event.x,dx:-event.dx}
                    : event;
                const value=detail?JSON.stringify(event):eventValue(motion);
                if (typeof value==='string') prepare(viewport,detail?'input-detail':event.type,item.bindingId,value);
            }
        }
        return scene;
    }
    function fileChunks(request) {
        if (!request || request!==scene.saveFile || typeof request.binding!=='string' || !Number.isSafeInteger(request.chunks) || request.chunks<0)
            throw Error('Invalid prepared export request');
        return runtime.fileChunks(request.binding,request.chunks);
    }
    function describe() {
        const doc=reflection.describe(),token=runtime.stage?.state?.token;
        // The host clock can advance without changing a control's ticket.
        if (token?.startsWith('catalog:')) doc.devices=runtime.project(token,'devices','',deviceSample(),'','');
        doc.providers=[];
        doc.capabilities=Array.from(capabilities.values());
        return doc;
    }
    return {dispatch,fileChunks,snapshot:()=>({source,offset}),geometry:input,describe,invoke:reflection.invoke,inspectPin:runtime.stage?.inspectPin};
}

// Both browser execution modes open the exact same resident pin and page.
export async function openWebScene({wasm,pin,story,notifications,page,display},observer) {
    const [binary,bundle]=await Promise.all([wasm.arrayBuffer(),pin.arrayBuffer()]);
    const runtime=await openGalleryRuntime({wasm:binary,pin:bundle,story,observer,page,display});
    try {
        const scene=createPreparedScene(runtime,{platform:'web',notifications});
        return {...scene,close:runtime.close};
    } catch(error) {
        runtime.close();
        throw error;
    }
}

// The shared renderer uses the Foil-provided UTF-8 stops and paint order.
export function readerHit(k,n,p,anchor) {
    const {rows,offset}=n.readerGeometry;
    const x=Math.max(0,Math.round(p.x-n.x)), y=offset+Math.max(0,Math.round(p.y-n.y));
    let best,score=Infinity;
    for (const row of rows) {
        if (anchor?.lock && anchor.cell!==row.begin) continue;
        const distance=k.distance(x,y,row.x,row.top,row.w,row.height);
        if (distance<score) {best=row;score=distance;}
    }
    if (!best) return null;
    const span=best.spans.find(s=>x<=s.endX) || best.spans.at(-1);
    const position=span?span.bytes[stopIndex(span.stops,i=>k.before(x,span.stops[i],span.stops[i+1]))]:best.begin;
    return {position,cell:best.begin,lock:best.lock};
}
// Lower bound, saturated at the final stop, matching goo_reading/stop.
// A byte between UTF-8 boundaries advances to the next physical stop.
function stopIndex(stops,atOrAfter) {
    let low=0,high=stops.length-1;
    while (low<high) {
        const mid=(low+high)>>>1;
        if (atOrAfter(mid)) high=mid; else low=mid+1;
    }
    return low;
}
function spanEdge({bytes,stops},byte) {
    return stops[stopIndex(bytes,i=>bytes[i]>=byte)];
}
export function projectReader(k,scene,n,p,g,previewPaint) {
    const geometry=n.readerGeometry;
    const y=Math.round(p.y-n.y);
    if (g.readerEdge || k.readerEdge(y,n.dragTopEdge,n.h-n.dragBottomEdge)) return false;
    const anchor=g.readerAnchor;
    const target=readerHit(k,n,p,anchor);
    if (!target) return false;
    if (anchor.position!==target.position) g.crossedStop=true;
    if (previewPaint?.source===scene && previewPaint.anchor===anchor && previewPaint.stop===target.position) return previewPaint;
    const lo=Math.min(anchor.position,target.position),hi=Math.max(anchor.position,target.position);
    const marks=new Map();
    for (const row of geometry.rows) {
        if (anchor.lock && row.begin!==anchor.cell) continue;
        for (const span of row.spans) {
            if (!k.selected(lo,hi,span.bytes[0],span.bytes.at(-1))) continue;
            const left=spanEdge(span,lo),right=spanEdge(span,hi);
            if (right>left) marks.set(span.before,{id:span.before+'/highlight',kind:'rect',x:n.x+left,
                y:n.y+row.top-geometry.offset,w:right-left,h:row.height,clip:n.clip,pane:n.pane,fill:geometry.fill});
        }
    }
    // Reuse source positions throughout the drag. Only the differential
    // oracle and observers need a materialized object for each paint item.
    if (g.readerList?.source!==scene) {
        const slots=new Map(),hide=[];
        scene.items.forEach((item,i)=>{
            if(item.pane!==n.pane) return;
            if(item.id.endsWith('/highlight')) hide.push([i,null]);
            else slots.set(item.id,i);
        });
        g.readerList={source:scene,slots,hide};
    }
    const patches=g.readerList.hide.slice();
    for(const [key,mark] of marks) {
        const i=g.readerList.slots.get(key);
        if(i===undefined) return false;
        patches.push([i,mark]);
    }
    patches.sort((a,b)=>a[0]-b[0]);
    return {source:scene,patches,anchor,stop:target.position,get scene(){
        const items=scene.items.slice();
        for(let p=patches.length-1;p>=0;--p) {
            const [i,mark]=patches[p];
            if(mark) items.splice(i,0,mark); else items.splice(i,1);
        }
        return {...scene,items};
    }};
}

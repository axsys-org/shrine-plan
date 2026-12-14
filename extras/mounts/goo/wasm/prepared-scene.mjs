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
export function separatePanes(result) {
    if (result.items.some(item=>item.kind==='scroll-pane')) {
        const panes=result.items.filter(item=>item.kind==='scroll-pane');
        result={...result,items:result.items.filter(item=>item.kind!=='scroll-pane'),scrollPanes:[...(result.scrollPanes || []),...panes]};
    }
    return result;
}
export function createPreparedScene(runtime,{platform='native',notifications=false}={}) {
    let viewport = {width:800,height:600};
    let source,scene,bindings,body,offset=0;
    const tickStart=performance.now();
    const scrollScene=createScrollProjection(runtime.project);
    // Resolve against the projected bindings: modal scope, clips, enabled
    // state and filter projections must match the scene the user is operating.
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
            ...viewport,page:scene.page,title:scene.title,focus:scene.focusTarget,controls};
    },(id,type,value)=>dispatch({type,id,value}));
    function project() {
        ({scene,offset,body}=scrollScene(source,offset));
        const active=new Map();
        const panes=scene.scrollPanes || [];
        const modal=scene.items.some(item=>item.modal);
        for (const item of [...scene.items,...panes]) {
            if (modal && !item.modal && item.interaction!=='dismiss') continue;
            if (item.enabled===false || item===body) continue;
            if (!item.action && !item.observeHover && item.interaction!=='hover' && !panes.includes(item)) continue;
            if (!item.id || !item.bindingId || active.has(item.id))
                throw new Error('Missing or ambiguous input binding for '+item.id);
            active.set(item.id,item);
        }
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
        if (typeof result.platformBinding==='string' && result.platformBinding) {
            result=runtime.prepare(next,'platform',result.platformBinding,platform);
        }
        if (result.notificationCapabilityBinding) result=runtime.prepare(next,'notification-capability',result.notificationCapabilityBinding,notifications?'true':'false');
        if (typeof result.calendarDateBinding==='string' && result.calendarDateBinding) {
            const today=new Date();
            const iso=[today.getFullYear(),today.getMonth()+1,today.getDate()].map(n=>String(n).padStart(2,'0')).join('-');
            result=runtime.prepare(next,'clock-date',result.calendarDateBinding,iso);
        }
        if (typeof result.calendarLocalTimeBinding==='string' && result.calendarLocalTimeBinding) {
            const now=new Date();
            const time=[now.getHours(),now.getMinutes(),now.getSeconds()].map(n=>String(n).padStart(2,'0')).join(':');
            result=runtime.prepare(next,'clock-time',result.calendarLocalTimeBinding,time);
        }
        result=separatePanes(result);
        if (result.page!==source?.page) offset=0;
        viewport=next;
        source=result;
        project();
    }
    function dispatch(event) {
        if (source && ['announcement','focusTarget','openUrl','copyText','consoleMessage','saveFile','desktopNotification','windowCommand','startAudioLevel','editorCommand'].some(key=>key in source)) {
            const {announcement,focusTarget,openUrl,copyText,consoleMessage,saveFile,desktopNotification,windowCommand,startAudioLevel,editorCommand,...rest}=source;
            source=rest;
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
    return {dispatch,fileChunks,geometry:runtime.project && geometry(runtime.project),
        describe:reflection.describe,invoke:reflection.invoke,inspectPin:runtime.stage?.inspectPin};
}

// Both browser execution modes open the exact same resident pin and page.
export async function openWebScene({wasm,pin,story,notifications,page},observer) {
    const [binary,bundle]=await Promise.all([wasm.arrayBuffer(),pin.arrayBuffer()]);
    const runtime=await openGalleryRuntime({wasm:binary,pin:bundle,story,observer,page});
    try {
        const scene=createPreparedScene(runtime,{platform:'web',notifications});
        return {...scene,filterModel:runtime.filterModel,filterBank:runtime.filterBank,close:runtime.close};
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
    let position=best.begin;
    if (span) {
        let low=0,high=span.stops.length-1;
        while (low<high) {
            const mid=(low+high)>>>1;
            if (k.before(x,span.stops[mid],span.stops[mid+1])) high=mid; else low=mid+1;
        }
        position=span.bytes[low];
    }
    return {position,cell:best.begin,lock:best.lock};
}
// The source offsets in Foil are UTF-8 bytes. Never index JavaScript text with them.
function spanEdge(span,byte) {
    const bytes=span.bytes;
    if (byte<=bytes[0]) return span.stops[0];
    if (byte>=bytes.at(-1)) return span.stops.at(-1);
    return span.stops[bytes.indexOf(byte)];
}
export function projectReader(k,scene,n,p,g,previewPaint) {
    const geometry=n.readerGeometry;
    const y=Math.round(p.y-n.y);
    if (y<n.dragTopEdge || y>n.h-n.dragBottomEdge || g.readerEdge) return false;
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
            if (span.bytes[0]>=hi || span.bytes.at(-1)<=lo) continue;
            const left=spanEdge(span,lo),right=spanEdge(span,hi);
            if (right>left) marks.set(span.before,{id:span.before+'/highlight',kind:'rect',x:n.x+left,
                y:n.y+row.top-geometry.offset,w:right-left,h:row.height,clip:n.clip,pane:n.pane,fill:geometry.fill});
        }
    }
    const items=[];
    for (const item of scene.items) {
        if (item.pane===n.pane) {
            if (item.id.endsWith('/highlight')) continue;
            const mark=marks.get(item.id);
            if (mark) {items.push(mark);marks.delete(item.id);}
        }
        items.push(item);
    }
    if (marks.size) return false;
    return {source:scene,scene:{...scene,items},anchor,stop:target.position};
}

// Differential oracle for retained selection. The native implementation
// reads the same Foil stops in host/reader.hpp.
export function withReaderPreview({dispatch,geometry:k}) {
    let drag;
    return event=>{
        const matching=drag && event.type==='drag' && event.id===drag.item.id;
        if (matching && event.phase==='move' && drag.source) {
            const {item,source}=drag;
            const p={x:item.x+event.x,y:item.y+event.y};
            const next=projectReader(k,source,item,p,drag,drag.paint);
            if (next) {
                drag.paint=next;
                drag.motion=event;
                return next.scene;
            }
            // Edge ticks change the coordinate system. Leave the rest of
            // this gesture to the reducer once it starts autoscrolling.
            drag.source=null;
            drag.motion=null;
        }
        if (matching && drag.crossedStop) event={...event,linkGesture:'drag'};
        // A different command may replace this frame. Publish any pending
        // selection first and never paint from the old frame afterwards.
        if (!matching && drag) {
            if (drag.motion) dispatch(drag.motion);
            drag.motion=null;
            drag.source=null;
        }
        if (event.type==='viewport' || (event.type==='drag' && event.phase!=='move')) drag=null;
        const source=dispatch(event);
        if (event.type==='drag' && event.phase==='begin') {
            const item=source.items.find(n=>n.id===event.id);
            if (item?.readerGeometry) {
                const readerAnchor=readerHit(k,item,{x:item.x+event.x,y:item.y+event.y});
                if (readerAnchor) drag={source,item,readerAnchor};
            }
        }
        return source;
    };
}

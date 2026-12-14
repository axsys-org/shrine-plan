import {readerHit,projectReader} from './wasm/prepared-scene.mjs';
import {openGallery} from './wasm/browser-scene.mjs';
import {createPainter} from './paint.js';

let canvas = document.querySelector('#gallery');
const status = document.querySelector('#status');
const options = new URL(location.href).searchParams;
const state = {focus: '', hover: '', keyboard: false, caret: 0, anchor: 0, pressed: '', drafts: new Map()};
const input = document.createElement('textarea');
// The OS input method, clipboard and native text editing commands use this input.
// All visible controls, text, selections and carets are painted into the GPU canvas.
input.setAttribute('aria-label', 'Goobase text input');
input.spellcheck = false;
input.tabIndex = -1;
Object.assign(input.style, {position: 'fixed', width: '1px', height: '1px', padding: 0,
    margin: 0, border: 0, opacity: 0, pointerEvents: 'none', fontSize: '16px'});
document.body.append(input);
canvas.tabIndex = 0;
canvas.style.touchAction = 'none';

let foilScene,stageObserver;
let touchPan, pointerPosition;
let painter, scene, gesture, hover = '', frames = 0;
let drawing = false, dirty = false, editing = '', composing = false, stopped = false;
const motionPreference=matchMedia('(prefers-reduced-motion: reduce)');
motionPreference.addEventListener('change',()=>{if (scene?.watchMotionPreference) send({type:'motionPreference',reduced:motionPreference.matches});});
let timer, inFlight = false, lastViewport = '', modalOrigin = '', lastSelection = '';
const queue = [];
const offsets = new Map();
const revisions = new Map();
const measure = document.createElement('canvas').getContext('2d');
const encoder = new TextEncoder();
const clamp = (n, lo, hi) => Math.max(lo, Math.min(hi, n));
const inside = (r, x, y) => x >= r.x && y >= r.y && x < r.x+r.w && y < r.y+r.h;
const byId=new Map();
let hitItems=[], indexedItems, hasModal=false;
let pendingFocus;
const find = id => pendingFocus && id===pendingFocus.field.id ? pendingFocus.field : byId.get(id);
const editable = n => n && (['input','otp-input','textarea','editor'].includes(n.kind) ||
    (n.kind === 'combobox' && n.searchable !== false && n.expanded));
const multiline = n => n && (n.multiline || ['textarea','editor'].includes(n.kind));
const focusable = n => n && n.enabled !== false && (n.action || editable(n));
const value = n => String(state.drafts.get(n.id) ?? n.value ?? '');
const modal = () => hasModal;
const byteIndex = (s, index) => encoder.encode(s.slice(0, index)).length;

function fail(error) {
    stopped = true;
    clearTimeout(timer);
    status.hidden = false;
    status.textContent = error.message || String(error);
    canvas.dataset.error = status.textContent;
    if (canvas.dataset.renderer==='webgpu' || options.get('renderer')==='webgpu') {
        const fallback=new URL(location.href);
        fallback.searchParams.set('renderer','webgl2');
        const link=document.createElement('a');
        link.href=fallback.href;
        link.textContent='Open with WebGL 2';
        status.append(' ',link);
    }
    console.error(error);
}
let paintRequest;
function draw(immediate=false) {
    dirty = true;
    if (!scene || !painter || drawing || stopped) return;
    if (immediate===true) {
        // A completed edit can still make this compositor frame. Consume any
        // queued draft paint so it cannot redraw the same result next frame.
        if (paintRequest!==undefined) cancelAnimationFrame(paintRequest);
        paintFrame();
    } else if (paintRequest===undefined) paintRequest=requestAnimationFrame(paintFrame);
}
async function paintFrame() {
    paintRequest=undefined;
    drawing=true;
    dirty = false;
    try {
        const current = scene;
        if(recovering) return;
        stageObserver?.submit?.(true);
        painter.draw(previewPaint?.source===current?previewPaint.scene:current, state);
        stageObserver?.submitted?.();
        syncAccessibleControls(current);
        canvas.dataset.page = current.page;
        canvas.dataset.frames = String(++frames);
        canvas.dispatchEvent(new CustomEvent('goobase-frame', {detail: {page: canvas.dataset.page, frames}}));
    } catch (error) {
        if(canvas.dataset.renderer==='webgpu' && error.name==='OperationError') await recover(error);
        else fail(error);
    }
    finally { drawing = false; if (dirty) draw(); }
}
// Screen readers consume the Foil controls alongside the canvas. Keeping
// native buttons in tab order also lets keyboard users leave the group normally.
const proxies=new Map();
const checkedRoles=['checkbox','switch','radio'];
const roles=['tab','treeitem','option','menuitem',...checkedRoles,'slider','combobox'];
function attribute(el,key,value) {
    if (el.getAttribute(key)===value) return;
    if (value==null) el.removeAttribute(key);
    else el.setAttribute(key,value);
}
let accessibleChoices, accessibleScene;
function syncAccessibleControls(current) {
    if (current === accessibleScene) return;
    accessibleScene=current;
    if (!accessibleChoices) {
        accessibleChoices=document.createElement('div');
        accessibleChoices.setAttribute('role','group');
        accessibleChoices.setAttribute('aria-label',canvas.getAttribute('aria-label'));
        Object.assign(accessibleChoices.style,{position:'absolute',width:'1px',height:'1px',
            overflow:'hidden',clipPath:'inset(50%)',whiteSpace:'nowrap',top:'0',left:'0'});
        canvas.after(accessibleChoices);
        canvas.tabIndex=-1;
        canvas.setAttribute('aria-hidden','true');
        input.setAttribute('aria-hidden',editing?'false':'true');
        // Keep one set of listeners as the visible window changes.
        accessibleChoices.addEventListener('click', e => { if (e.target.id) primary(find(e.target.id)); });
        accessibleChoices.addEventListener('focusin', ({target}) => {
            state.keyboard=target.matches(':focus-visible');
            focus(find(target.id),false,true);
            draw();
        });
        accessibleChoices.addEventListener('focusout', ({target}) => {
            if (state.focus===target.id && !editable(find(target.id))) focus(undefined,false);
        });
        accessibleChoices.addEventListener('keydown', e => {
            if (e.key!=='Tab' || modal()) keydown(e);
        });
    }
    const modalOpen=current.items.some(i=>i.modal);
    const radioStops=new Map(), controls=new Map();
    for (const n of current.items) {
        if (modalOpen && !n.modal) continue;
        if (n.kind==='radio' && n.group && n.enabled!==false &&
            (!radioStops.has(n.group) || n.value==='true')) radioStops.set(n.group,n.id);
        if (n.tabStop===false && n.role!=='tab' && n.role!=='treeitem') continue;
        if (n.action || checkedRoles.includes(n.kind)) controls.set(n.id,n);
    }
    // Retained rows can enter at either end. Keep DOM tab order identical
    // to the prepared order even after scrolling backwards or clearing a query.
    for (const [id,el] of proxies) if (!controls.has(id)) {
        el.remove();
        proxies.delete(id);
    }
    let cursor=accessibleChoices.firstElementChild;
    for (const [id,n] of controls) {
        let el=proxies.get(id);
        if (!el) {
            el=document.createElement('button');
            el.type='button';
            el.id=id;
            proxies.set(id,el);
        }
        if (el===cursor) cursor=cursor.nextElementSibling;
        else if (el.isConnected && accessibleChoices.moveBefore) accessibleChoices.moveBefore(el,cursor);
        else accessibleChoices.insertBefore(el,cursor);
        if (el.textContent!==(n.label??'')) el.textContent=n.label??'';
        const role=editable(n)?'textbox':roles.includes(n.role)?n.role:roles.includes(n.kind)?n.kind:'button';
        const tab=n.kind==='radio' && n.group ? radioStops.get(n.group)===id : n.tabStop!==false;
        if (el.tabIndex!==(tab?0:-1)) el.tabIndex=tab?0:-1;
        if (el.disabled!==(n.enabled===false)) el.disabled=n.enabled===false;
        attribute(el,'role',role);
        attribute(el,'aria-label',role==='textbox'?n.label || n.placeholder || id:null);
        attribute(el,'aria-selected',role==='tab'?String(tab):null);
        attribute(el,'aria-pressed',typeof n.pressed==='boolean'?String(n.pressed):null);
        attribute(el,'aria-checked',checkedRoles.includes(n.kind)?n.value:null);
        attribute(el,'aria-valuemin',n.kind==='slider'?'0':null);
        attribute(el,'aria-valuemax',n.kind==='slider'?String(n.maximum):null);
        attribute(el,'aria-valuenow',n.kind==='slider'?n.value:null);
    }
    const fallback=modalOpen && !accessibleChoices.contains(document.activeElement) && document.activeElement!==input;
    const focused=current.focusTarget || (fallback ? (state.focus || accessibleChoices.querySelector('[tabindex="0"]')?.id) : '');
    if (focused && !editable(find(focused))) document.getElementById(focused)?.focus({preventScroll:true});
}
const announcementRegions=new Map();
function setupAnnouncements() {
    for (const priority of ['polite','assertive']) {
        const region=document.createElement('div');
        region.setAttribute('aria-live',priority);
        region.setAttribute('aria-atomic','true');
        Object.assign(region.style,{position:'absolute',width:'1px',height:'1px',
            overflow:'hidden',clipPath:'inset(50%)',whiteSpace:'nowrap',top:'0',left:'0'});
        document.body.append(region);
        announcementRegions.set(priority,region);
    }
}
function announce(note) {
    const region=announcementRegions.get(note.assertive?'assertive':'polite');
    region.replaceChildren(document.createTextNode(note.text));
}
function viewport() {
    const r = canvas.getBoundingClientRect();
    return {width: Math.max(1,Math.round(r.width)), height: Math.max(1,Math.round(r.height)), pixelDensity: devicePixelRatio || 1};
}
async function savePreparedFile(file) {
    const chunks=foilScene.fileChunks(file);
    if (window.showSaveFilePicker) {
        try {
            const selected=await window.showSaveFilePicker({suggestedName:file.name});
            const out=await selected.createWritable();
            try { for await (const part of chunks) await out.write(part); await out.close(); }
            catch(error) { await out.abort(); throw error; }
            return;
        } catch(error) {
            if (error.name==='AbortError') return;
            if (error.name!=='SecurityError') throw error;
        }
    }
    // Browsers without a writable file handle download the generated parts as one Blob.
    const parts=[];
    for await (const chunk of chunks) {
        parts.push(chunk);
        if ((parts.length & 7)===0) await new Promise(resolve=>setTimeout(resolve,0));
    }
    const href=URL.createObjectURL(new Blob(parts,{type:file.mime}));
    const link=document.createElement('a');
    link.href=href;
    link.download=file.name;
    link.click();
    setTimeout(()=>URL.revokeObjectURL(href),30000);
}
function setScene(next,event) {
    const wasModal = modal(), oldPage = scene?.page, watchedMotion=scene?.watchMotionPreference;
    if (previewPaint?.source!==next) previewPaint=undefined;
    scene = next;
    if (!Array.isArray(scene.items)) throw new Error('Foil returned no prepared items.');
    if (scene.items!==indexedItems) {
        indexedItems=scene.items;
        hasModal=indexedItems.some(n=>n.modal);
        byId.clear();
        hitItems=[];
        for (const n of indexedItems) {
            if (!byId.has(n.id)) byId.set(n.id,n);
            if ((!hasModal || n.modal || n.interaction==='dismiss') &&
                (focusable(n) || n.observeHover || n.interaction==='hover')) hitItems.push(n);
        }
    }
    if (oldPage && scene.page !== oldPage) {
        const pendingId=pendingFocus?.field.id;
        const draft=state.drafts.get(pendingId);
        state.drafts.clear();
        if (draft!==undefined) state.drafts.set(pendingId,draft);
        offsets.clear();
        hover = '';
        state.hover = '';
    }
    if (pointerPosition && !gesture) updatePointerPaint(hit(pointerPosition.x,pointerPosition.y));
    if (!wasModal && modal()) modalOrigin = state.focus;
    let target = typeof next.focusTarget === 'string' ? next.focusTarget : state.focus;
    if (next.focusTarget == null && wasModal && !modal() && find(modalOrigin)) target = modalOrigin;
    if (modal() && !find(target)?.modal) target = next.items.find(n => n.modal && focusable(n) && n.tabStop !== false)?.id || '';
    if (pendingFocus && pendingFocus.event===event) {
        const {field,revision}=pendingFocus;
        if (revisions.get(field.id)===revision) state.drafts.delete(field.id);
        pendingFocus=undefined;
    }
    focus(pendingFocus?.field || find(target), false);
    if (next.watchMotionPreference && !watchedMotion) send({type:'motionPreference',reduced:motionPreference.matches});
    if (next.copyText != null) navigator.clipboard?.writeText(next.copyText).catch(console.warn);
    if (next.announcement) announce(next.announcement);
    if (next.windowCommand?.op==='title') document.title=String(next.windowCommand.value);
    if (next.windowCommand?.op==='fullscreen') {
        const pending=document.fullscreenElement?document.exitFullscreen():document.documentElement.requestFullscreen?.();
        pending?.catch(error=>console.warn(error.message));
    }
    if (next.saveFile) savePreparedFile(next.saveFile).finally(()=>foilScene.closeExport?.(next.saveFile)).catch(error=>console.error('Export failed:',error.message));
    if (next.desktopNotification && typeof Notification==='function') {
        const {title,body,tag}=next.desktopNotification;
        const show=()=>new Notification(title,{body,tag});
        if (Notification.permission==='granted') show();
        else if (Notification.permission==='default') Notification.requestPermission().then(p=>{if(p==='granted') show();}).catch(console.warn);
    }
    if (next.consoleMessage) console.log(next.consoleMessage);
    if (next.openUrl && /^https?:\/\//i.test(next.openUrl)) window.open(next.openUrl,'_blank','noopener');
    clearTimeout(timer);
    if (!document.hidden && (next.tick || next.wakeAfterMs)) {
        timer = setTimeout(() => send({type:'tick'}, 'tick'), next.tick ? 16 : Math.max(1,next.wakeAfterMs));
    }
    draw(event?.type==='input' && editing===event.id && !state.drafts.has(event.id));
}
// Replace successive samples for the same source, but preserve transitions such
// as pointer-down, pointer-up, page selection, and edits for different fields.
function send(event, merge = '', revision = undefined) {
    if (!scene || stopped) return;
    const work = {event, merge, revision};
    if (merge && queue.at(-1)?.merge === merge) queue[queue.length-1] = work;
    else queue.push(work);
    drain();
}
async function drain() {
    if (inFlight || stopped) return;
    inFlight = true;
    try {
        while (queue.length && !stopped) {
            const {event, revision} = queue.shift();
            if(event.inspect){
                try {
                    const result=await foilScene[event.inspect](...event.args);
                    if(event.inspect==='invoke' && result.ok) {
                        setScene(result.reply);
                        event.resolve({ok:true});
                    } else event.resolve(result);
                } catch(error) {event.reject(error);}
                continue;
            }
            const next = await foilScene.dispatch(event);
            if (revision !== undefined && revisions.get(event.id) === revision) state.drafts.delete(event.id);
            if (event.type === 'scroll' && offsets.get(event.id) === event.offset) offsets.delete(event.id);
            // A fast drag can complete before Foil has acknowledged pointer-down.
            // Keep the final painted selection until the matching release is applied.
            if (finishedReaderStarts.has(event)) continue;
            setScene(next,event);
            if (event===gesture?.readerBegin) {
                gesture.readerBegin=null;
                if (gesture.readerPoint && !gesture.readerEdge) moveReader(gesture,gesture.readerPoint);
            }
        }
    } catch (error) { fail(error); }
    finally { inFlight = false; }
}
function selection() {
    if (!editing) return;
    const backward = input.selectionDirection === 'backward';
    const anchor = backward ? input.selectionEnd : input.selectionStart;
    const caret=backward ? input.selectionStart : input.selectionEnd;
    if (anchor===state.anchor && caret===state.caret) return;
    state.anchor=anchor;
    if (caret!==state.caret) {
        state.caretUpstream=false;
        state.arrowColumn=undefined;
    }
    state.caret=caret;
    draw();
}
function focus(n, keyboardAction, requestInput = keyboardAction) {
    const id = focusable(n) ? n.id : '';
    const changed = state.focus !== id;
    const wasEditing = editing;
    state.focus = id;
    editing = editable(n) && id ? id : '';
    input.setAttribute('aria-hidden',editing?'false':'true');
    if (editing) {
        if (changed) {
            state.caretUpstream=false;
            state.arrowColumn=undefined;
        }
        const text = value(n);
        input.style.left = clamp(n.x + 8, 0, innerWidth-2)+'px';
        input.style.top = clamp(n.y + 8, 0, innerHeight-2)+'px';
        input.readOnly = !!(n.readOnly || n.readonly || scene.inputsLocked);
        input.setAttribute('aria-label', n.label || n.placeholder || n.id);
        if (input.value !== text && !composing) {
            const start = input.selectionStart, end = input.selectionEnd, direction = input.selectionDirection;
            input.value = text;
            if (!changed) input.setSelectionRange(start,end,direction);
        }
        if (changed || !wasEditing) {
            input.focus({preventScroll:true});
            input.setSelectionRange(input.value.length,input.value.length);
            selection();
        } else if (requestInput && document.activeElement!==input) {
            input.focus({preventScroll:true});
        }
    } else if (changed || wasEditing) {
        if (document.activeElement === input) canvas.focus({preventScroll:true});
        state.anchor = state.caret = 0;
    }
    if (changed && keyboardAction && n?.notifyTabFocus) send({type:'focus',id});
    if (changed && scene?.items.some(item => item.observeInputFocus))
        send({type:'input-focus',id:editing});
    if (changed) draw();
}
function updateValue(n, text, extra = {}) {
    if (scene.inputsLocked || n.readOnly || n.readonly) return;
    const rev = (revisions.get(n.id) || 0) + 1;
    revisions.set(n.id, rev);
    state.drafts.set(n.id,text);
    const event = {type:'input',id:n.id,value:text,...extra};
    send(event, n.editingModel ? '' : 'input/'+n.id, rev);
    draw();
}
function commitText() {
    const n = find(editing);
    if (!n || composing) return;
    const before = value(n), after = input.value;
    selection();
    if (before === after) return;
    let extra = {};
    if (n.editingModel) {
        let start=0, oldEnd=before.length, newEnd=after.length;
        while (start<oldEnd && start<newEnd && before[start]===after[start]) start++;
        while (oldEnd>start && newEnd>start && before[oldEnd-1]===after[newEnd-1]) { oldEnd--; newEnd--; }
        extra = {anchor:byteIndex(after,state.anchor),caret:byteIndex(after,state.caret),
            editBegin:byteIndex(before,start),editEnd:byteIndex(before,oldEnd)};
    }
    updateValue(n,after,extra);
}
input.addEventListener('paste',e=>{
    const n=find(editing);
    if (!n?.pasteImages || n.readOnly || n.readonly || scene.inputsLocked) return;
    const images=Array.from(e.clipboardData?.files || []).filter(file=>file.type.startsWith('image/'));
    if (!images.length) return;
    e.preventDefault();
    for (const file of images) send({type:'paste-image',id:n.id,mime:file.type,bytes:file.size});
});
input.addEventListener('input', commitText);
input.addEventListener('compositionstart', () => { composing=true; });
input.addEventListener('compositionend', () => { composing=false; commitText(); });
input.addEventListener('select', selection);
document.addEventListener('selectionchange', () => {
    if (document.activeElement !== input || !editing) return;
    selection();
    const n=find(editing);
    if (n?.editingModel && !composing) {
        const caret=byteIndex(input.value,state.caret), anchor=byteIndex(input.value,state.anchor);
        const signature=JSON.stringify([n.id,anchor,caret]);
        if (signature!==lastSelection) {
            lastSelection=signature;
            send({type:'editor-selection',id:n.id,caret,anchor},'selection/'+n.id);
        }
    }
});
function hit(x,y) {
    return hitItems.findLast(n=>(!n.clip || inside(n.clip,x,y)) && inside(n,x,y));
}
function point(e) {
    const r=canvas.getBoundingClientRect();
    return {x:e.clientX-r.left,y:e.clientY-r.top};
}
function cursor(n) {
    if (editable(n) || n?.textSelection) return 'text';
    if (n?.interaction==='drag') return n.cursor || 'grab';
    return n?.action ? 'pointer' : 'default';
}
function updatePointerPaint(n) {
    const style=cursor(n);
    if (canvas.style.cursor!==style) canvas.style.cursor=style;
    const id=n?.enabled!==false && (n?.hoverFill || n?.hoverInk) ? n.id : '';
    if (id===state.hover) return;
    state.hover=id;
    draw();
}
function setCaret(n,x,y,extend=false) {
    state.arrowColumn=undefined;
    const clip=n.clip;
    const top=clip?Math.max(n.y,clip.y):n.y, bottom=clip?Math.min(n.y+n.h,clip.y+clip.h):n.y+n.h;
    const hit=painter.caretHit(n.id,x,y,{y:top,h:bottom-top});
    if (hit) {
        const measured=hit.index;
        const anchor=extend?state.anchor:measured;
        input.setSelectionRange(Math.min(measured,anchor),Math.max(measured,anchor),measured<anchor?'backward':'forward');
        selection();
        state.caretUpstream=hit.upstream;
        return;
    }
    const text=input.value, size=n.size || 14;
    const lines=text.split('\n');
    const line=clamp(Math.floor((y-n.y-(n.paddingTop ?? 6))/(n.lineHeight || size*1.45)),0,lines.length-1);
    const left=n.lines?.[0]?.x ?? n.x+8;
    measure.font=size+'px '+(n.font || 'sans-serif');
    const chars=Array.from(lines[line]);
    let lo=0, hi=chars.length;
    while(lo<hi) {
        const mid=(lo+hi)>>1;
        if(measure.measureText(chars.slice(0,mid).join('')).width+measure.measureText(chars[mid]).width/2 < x-left) lo=mid+1;
        else hi=mid;
    }
    const pos=(line ? lines.slice(0,line).join('\n').length+1 : 0)+chars.slice(0,lo).join('').length;
    const anchor=extend ? state.anchor : pos;
    input.setSelectionRange(Math.min(pos,anchor),Math.max(pos,anchor),pos<anchor?'backward':'forward');
    selection();
}
// Continue extending a captured selection while the pointer rests outside the field.
let selectionTimer;
function dragCaret(g,p) {
    clearTimeout(selectionTimer);
    const n=find(g.item.id);
    if (!n || editing!==n.id) return;
    setCaret(n,p.x,p.y,true);
    const top=Math.max(n.y,n.clip?.y??n.y);
    const bottom=Math.min(n.y+n.h,n.clip?n.clip.y+n.clip.h:Infinity);
    const distance=p.y<top?p.y-top:p.y>=bottom?p.y-bottom+1:0;
    if (!distance || !multiline(n)) return;
    function advance() {
        if (gesture!==g || !painter.scrollField(n.id,Math.sign(distance))) return;
        setCaret(n,p.x,p.y,true);
        selectionTimer=setTimeout(advance,Math.max(20,85-Math.min(65,Math.abs(distance))));
    }
    selectionTimer=setTimeout(advance,50);
}
function primary(n) {
    if (!n || n.enabled===false) return;
    if (n.interaction==='dismiss') send({type:'dismiss',id:n.id,focus:state.focus});
    else if (n.kind==='combobox') send({type:'combo',id:n.id,action:'open'});
    else if (n.activateOnClick) send({type:'activate',id:n.id});
    else if (n.kind==='checkbox' || n.kind==='switch') updateValue(n,value(n)==='true'?'false':'true');
    else if (n.kind==='radio' && value(n)==='true') return;
    else send({type:'activate',id:n.id});
}
function dragEvent(g,p,phase) {
    const event={type:'drag',id:g.item.id,phase,x:p.x-g.item.x,y:p.y-g.item.y,dx:p.x-g.start.x,dy:p.y-g.start.y};
    if (g.crossedStop) event.linkGesture='drag';
    return event;
}
// Foil supplies the valid line, exact caret stops and paint order. A captured
// pointer can extend the highlight across the eligible visible rows.
let previewPaint;
const finishedReaderStarts=new WeakSet();
function previewRuns(n,p,g,immediate=false) {
    const next=projectReader(scene,n,p,g,previewPaint);
    if (!next) return false;
    if (previewPaint!==next) {
        previewPaint=next;
        draw(immediate);
    }
    return true;
}
// Chromium holds pointermove until a rendering opportunity. While a mouse
// selection is captured, let the first new stop through early. The normal
// coalesced move still supplies the latest point, including edge scrolling.
function sampleReader(e) {
    const g=gesture;
    if (!g?.readerAnchor || g.pointer!==e.pointerId || g.sampled || g.readerEdge) return;
    const n=find(g.item.id), before=previewPaint;
    if (!n?.readerGeometry) return;
    const p=point(e);
    if (previewRuns(n,p,g,true) && previewPaint!==before) {
        g.readerPoint=p;
        g.sampled=true;
        requestAnimationFrame(()=>{g.sampled=false;});
    }
}
function previewReader(n,p,g) {
    if (g.readerAnchor && n?.readerGeometry) return previewRuns(n,p,g);
    const hint=n?.selectionPreview;
    if (!n?.latestDrag || !hint || !inside(n,p.x,p.y) || (n.clip && !inside(n.clip,p.x,p.y))) return false;
    const x=Math.round(p.x-n.x),y=Math.round(p.y-n.y);
    const rows=n.selectionRows || [{...hint,index:0,begin:0}];
    if (!n.selectionRows && !inside(hint,x,y)) return false;
    const target=rows.find(row=>y>=row.y && y<row.y+row.h);
    if (!target) return false;
    const origin=hint.index??0;
    const first=Math.min(origin,target.index),last=Math.max(origin,target.index);
    const selected=rows.filter(row=>row.index>=first && row.index<=last);
    // Only preview contiguous rows. The reducer handles gaps.
    if (selected.length!==last-first+1) return false;
    const stops=target.stops;
    let low=0,high=stops.length-1;
    while (low<high) {
        const mid=(low+high)>>>1;
        if (2*x<stops[mid]+stops[mid+1]) high=mid; else low=mid+1;
    }
    if (previewPaint?.source===scene && previewPaint.row===target.index && previewPaint.stop===low) return true;
    const anchor=(hint.begin??0)+hint.anchor, caret=target.begin+low;
    const lo=Math.min(anchor,caret),hi=Math.max(anchor,caret);
    const marks=new Map();
    for (const line of selected) {
        const end=line.stops.length-1;
        const x1=line.stops[clamp(lo-line.begin,0,end)],x2=line.stops[clamp(hi-line.begin,0,end)];
        if (x2>x1) marks.set(line.before,{id:line.highlight,kind:'rect',x:n.x+x1,y:n.y+line.top,
            w:x2-x1,h:line.height,clip:n.clip,pane:n.pane,fill:hint.fill});
    }
    const items=[];
    for (const item of scene.items) {
        const mark=marks.get(item.id);
        if (mark && item.kind==='text' && item.pane===n.pane) {
            items.push(mark);
            marks.delete(item.id);
        }
        items.push(item);
    }
    if (marks.size) return false;
    previewPaint={source:scene,scene:{...scene,items},row:target.index,stop:low};
    draw();
    return true;
}
function moveReader(g,p) {
    g.readerPoint=p;
    if (g.readerBegin && !g.readerAnchor) return;
    if (previewReader(find(g.item.id),p,g)) return;
    previewPaint=undefined;
    const ev=dragEvent(g,p,'move');
    const n=find(g.item.id);
    if (!n) return;
    const edge=ev.y<(n?.dragTopEdge || 0)?-1:ev.y>n.h-(n?.dragBottomEdge || 0)?1:0;
    const coalesce=n.latestDrag && (g.readerEdge??0)===edge;
    g.readerEdge=edge;
    send(ev,coalesce?'drag/'+n.id:'');
}
function slide(n,p) {
    const t=clamp((p.x-n.x)/n.w,0,1);
    const v=String(Math.round((n.rtl?1-t:t)*n.maximum));
    if (value(n)!==v) updateValue(n,v);
}
const renderer=options.get('renderer') || 'auto';
const surfaceEvents=[],viewportObserver=new ResizeObserver(resized);
function listen(...args) {
    surfaceEvents.push(args);
    canvas.addEventListener(...args);
}
function title() {
    document.title='Goobase · Foil · '+(canvas.dataset.renderer==='webgl2'?'WebGL 2':'WebGPU');
}
try {
    painter=await createPainter(canvas,renderer);
    canvas=painter.canvas;
    title();
} catch (error) {
    fail(error);
    throw error;
}
// Replace only the GPU surface. Keep the worker, session and current drafts.
let recovering=false;
async function recover(reason) {
    if(stopped || recovering) return;
    if(renderer!=='auto' || canvas.dataset.renderer!=='webgpu') return fail(reason);
    recovering=true;
    try {
        const next=await createPainter(canvas.cloneNode(false),'webgl2');
        if(stopped) { next.destroy(); return; }
        const focused=document.activeElement===canvas;
        if(gesture) release({pointerId:gesture.pointer},true);
        touchPan=null;
        viewportObserver.disconnect();
        painter.destroy();
        canvas.replaceWith(next.canvas);
        painter=next;
        canvas=next.canvas;
        for(const args of surfaceEvents) canvas.addEventListener(...args);
        viewportObserver.observe(canvas);
        if(focused) canvas.focus({preventScroll:true});
        title();
        draw();
    } catch(error) { fail(error); }
    finally { recovering=false; }
}
listen('goobase-device-lost',event=>recover(event.detail));
listen('pointerdown', e => {
    if (!scene || gesture || e.button!==0) return;
    e.preventDefault();
    const p=point(e), n=hit(p.x,p.y), prior=find(state.focus);
    if (e.pointerType==='touch' && !editable(n) && !n?.maximum && n?.interaction!=='drag') {
        const panes=(scene.scrollPanes || []).filter(pane=>inside(pane,p.x,p.y) && (!modal() || pane.modal)).reverse();
        if (panes.length) {
            touchPan={pointer:e.pointerId,start:p,last:p,panes,active:false,horizontal:false};
            canvas.setPointerCapture(e.pointerId);
        }
    }
    if (prior?.kind==='combobox' && prior.expanded && n?.id!==prior.id && n?.group!==prior.id)
        send({type:'combo',id:prior.id,action:'dismiss'});
    const proxy = n && document.getElementById(n.id);
    if (proxy && !editable(n)) proxy.focus({preventScroll:true});
    else if (!editable(n)) canvas.focus({preventScroll:true});
    // Focusing the accessibility proxy above can synchronously fire a focus event.
    state.keyboard=false;
    const extend=state.focus===n?.id && e.shiftKey;
    if (n?.kind!=='combo-option' && n?.interaction!=='dismiss') focus(n,false,true);
    state.pressed=n?.id || '';
    if (n) {
        gesture={pointer:e.pointerId,item:n,start:p};
        canvas.setPointerCapture(e.pointerId);
        if (n.interaction==='drag') {
            const begin=dragEvent(gesture,p,'begin');
            if (n.textSelection) {
                if (n.readerGeometry) {
                    gesture.readerAnchor=readerHit(n,p);
                    if (gesture.readerAnchor) {
                        previewRuns(n,p,gesture);
                        if (e.pointerType==='mouse') canvas.addEventListener('pointerrawupdate',sampleReader);
                    }
                } else {
                    begin.selectionPreviewVersion=1;
                    previewPaint=undefined;
                }
                gesture.readerBegin=begin;
            }
            send(begin);
        }
        else if (n.maximum) slide(n,p);
        else if (editable(n)) {
            setCaret(n,p.x,p.y,extend);
            if (e.detail>=2 && !extend && n.annotations?.length) {
                const pos=byteIndex(input.value,state.caret);
                const mark=n.annotations.find(a=>a.kind==='token' && a.begin<=pos && pos<a.end);
                if (mark) send({type:'activate-token',id:n.id,begin:mark.begin,end:mark.end});
            }
        }
    }
    draw();
});
listen('pointermove', e => {
    const p=point(e), g=gesture;
    if (touchPan?.pointer===e.pointerId) {
        const pan=touchPan, dx=p.x-pan.start.x, dy=p.y-pan.start.y;
        if (!pan.active && Math.max(Math.abs(dx),Math.abs(dy))>6) {
            pan.horizontal=Math.abs(dx)>Math.abs(dy);
            if (pan.panes.some(i=>Boolean(i.horizontal)===pan.horizontal && i.maxOffset>0)) {
                pan.active=true;
                gesture=null;
                state.pressed='';
            }
        }
        if (pan.active) {
            const delta=pan.horizontal?pan.last.x-p.x:pan.last.y-p.y;
            for (const original of pan.panes) {
                const pane=scene.scrollPanes.find(i=>i.id===original.id);
                if (pane && Boolean(pane.horizontal)===pan.horizontal && scroll(pane,delta)) break;
            }
            pan.last=p;
            return;
        }
    }
    if (g && e.pointerId===g.pointer) {
        if (g.item.textSelection && g.item.interaction==='drag') moveReader(g,p);
        else if (g.item.interaction==='drag') send(dragEvent(g,p,'move'),'drag/'+g.item.id);
        else if (g.item.maximum) slide(g.item,p);
        else if (editable(g.item)) dragCaret(g,p);
        return;
    }
    if (e.pointerType==='touch') return;
    pointerPosition=p;
    const n=hit(p.x,p.y);
    updatePointerPaint(n);
    const next=n && (n.observeHover || (n.interaction==='hover' && !n.paintOnlyHover)) ? n.id : '';
    if (hover && next!==hover) send({type:'hover',id:hover,inside:false});
    if (next && (next!==hover || n.hoverMotion)) send({type:'hover',id:next,inside:true,x:p.x-n.x,y:p.y-n.y},'hover/'+next);
    hover=next;
});
listen('pointerleave', () => {
    pointerPosition=undefined;
    updatePointerPaint(undefined);
    if (!gesture && hover) { send({type:'hover',id:hover,inside:false}); hover=''; }
});
function release(e,cancelled) {
    if (touchPan?.pointer===e.pointerId) {
        const moved=touchPan.active;
        touchPan=null;
        if (moved) {
            if (canvas.hasPointerCapture(e.pointerId)) canvas.releasePointerCapture(e.pointerId);
            draw();
            return;
        }
    }
    if (!gesture || gesture.pointer!==e.pointerId) return;
    canvas.removeEventListener('pointerrawupdate',sampleReader);
    const p=point(e), g=gesture, n=g.item;
    clearTimeout(selectionTimer);
    if (!cancelled && editable(n) && n.interaction!=='drag' && (p.x!==g.start.x || p.y!==g.start.y))
        setCaret(find(n.id)||n,p.x,p.y,true);
    gesture=null;
    state.pressed='';
    if (canvas.hasPointerCapture(e.pointerId)) canvas.releasePointerCapture(e.pointerId);
    if (n.interaction==='drag') {
        if (n.textSelection && !cancelled && previewReader(find(n.id),p,g) && g.readerBegin)
            finishedReaderStarts.add(g.readerBegin);
        send(dragEvent(g,cancelled?g.start:p,cancelled && n.textSelection?'cancel':'end'));
    }
    else if (!cancelled && n.maximum) slide(n,p);
    else if (!cancelled && !editable(n) && hit(p.x,p.y)?.id===n.id) primary(n);
    draw();
}
listen('pointerup', e => release(e,false));
listen('pointercancel', e => release(e,true));
listen('lostpointercapture',e=>{
    if (e.pointerId===gesture?.pointer) canvas.removeEventListener('pointerrawupdate',sampleReader);
});
const wordSegments=new Intl.Segmenter(undefined,{granularity:'word'});
listen('click',e=>{
    if (e.detail!==2 && e.detail!==3) return;
    const p=point(e), n=hit(p.x,p.y);
    if (!editable(n) || n.id!==editing) return;
    const text=input.value;
    if (!text.length) return;
    let start,end;
    if (e.detail===2) {
        const segment=wordSegments.segment(text).containing(Math.min(state.caret,text.length-1));
        start=segment.index; end=start+segment.segment.length;
    } else {
        start=state.caret===0?0:text.lastIndexOf('\n',state.caret-1)+1;
        const newline=text.indexOf('\n',state.caret);
        end=newline<0?text.length:newline+1;
    }
    input.setSelectionRange(start,end,'forward');
    selection();
});
listen('contextmenu', e => {
    const p=point(e), n=hit(p.x,p.y);
    if (!n?.contextMenu) return;
    e.preventDefault();
    focus(n,false);
    if (editable(n)) setCaret(n,p.x,p.y);
    send({type:'contextMenu',id:n.id,x:p.x-n.x,y:p.y-n.y,windowX:p.x,windowY:p.y,caret:editable(n)?byteIndex(input.value,state.caret):0});
});
function scroll(p,delta) {
    const offset=Math.round(clamp((offsets.get(p.id) ?? p.offset ?? 0)+delta,0,p.maxOffset));
    if (offset===(offsets.get(p.id) ?? p.offset ?? 0)) return false;
    offsets.set(p.id,offset);
    send({type:'scroll',id:p.id,offset},'scroll/'+p.id);
    return true;
}
listen('wheel', e => {
    if (!scene || e.ctrlKey) return;
    e.preventDefault();
    const {x,y}=point(e);
    const horizontal=e.shiftKey || Math.abs(e.deltaX)>Math.abs(e.deltaY);
    const delta=horizontal?(e.deltaX || e.deltaY):e.deltaY;
    for (const p of [...scene.scrollPanes || []].reverse()) {
        if (Boolean(p.horizontal)!==horizontal || (modal()&&!p.modal) || !inside(p,x,y)) continue;
        const unit=e.deltaMode===1?(p.lineStep || 24):e.deltaMode===2?(horizontal?p.w:p.h):1;
        if(scroll(p,delta*unit)) break;
    }
},{passive:false});
function tab(backwards) {
    const items=scene.items, current=items.indexOf(find(state.focus));
    const start=current<0?(backwards?0:-1):current, m=modal();
    for (let step=1;step<=items.length;step++) {
        const n=items[(start+(backwards?-step:step)+items.length)%items.length];
        if (!focusable(n) || n.tabStop===false || n.kind==='combo-option' || (m && !n.modal)) continue;
        const c=n.clip;
        if (c && (n.x+n.w<=c.x || n.y+n.h<=c.y || n.x>=c.x+c.w || n.y>=c.y+c.h)) continue;
        if(n.kind==='radio' && value(n)!=='true') {
            const group=items.filter(i=>i.kind==='radio' && i.group===n.group && focusable(i));
            if ((group.find(i=>value(i)==='true') || group[0])!==n) continue;
        }
        focus(n,true);
        if (!editable(n)) document.getElementById(n.id)?.focus({preventScroll:true});
        return;
    }
}
const keys={Enter:'Return',' ':'Space',ArrowDown:'Down',ArrowUp:'Up',ArrowLeft:'Left',ArrowRight:'Right'};
function keydown(e) {
    // Copy can be invoked before releasing a captured selection. Commit the
    // latest painted position to Foil before asking it for clipboard text.
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase()==='c' && previewPaint && gesture?.readerPoint) {
        send(dragEvent(gesture,gesture.readerPoint,'move'));
    }
    if (!scene || composing || e.isComposing || e.key==='Process') return;
    const n=find(state.focus), key=keys[e.key] || e.key, ctrl=e.ctrlKey || e.metaKey;
    const binding=ctrl && e.key.length===1 ? 'Ctrl+'+(e.shiftKey?'Shift+':'')+e.key.toUpperCase() : key;
    if (key==='Tab' || key==='F10' || (!editable(n) && ['Left','Right','Down','Up','Return','Space','Home','End'].includes(key))) {
        state.keyboard=true;
        draw();
    }
    const handle=() => e.preventDefault();
    if ((ctrl || e.altKey) && e.key.length===1) {
        const chord=[e.metaKey?'Cmd':'',e.ctrlKey?'Ctrl':'',e.altKey?'Alt':'',e.shiftKey?'Shift':'',e.key.toUpperCase()].filter(Boolean).join('+');
        if(scene.windowKeys?.includes(chord)) {
            handle();
            const event={type:'window-key',key:chord,focus:state.focus};
            const hint=scene.windowTextFocus?.[chord];
            if (hint) {
                // The shortcut can be followed by typing before the worker answers.
                const field={kind:'input',action:true,x:0,y:0,...byId.get(hint.id),...hint};
                const revision=(revisions.get(field.id)||0)+1;
                revisions.set(field.id,revision);
                state.drafts.set(field.id,field.value);
                pendingFocus={event,field,revision};
                focus(field,true,true);
            }
            send(event);
            return;
        }
    }
    if(key==='Escape' && !n?.keys?.includes?.('Escape')) {
        const catchAll=scene.items.findLast(i=>i.interaction==='dismiss');
        if(catchAll) {handle();send({type:'dismiss',id:catchAll.id,focus:state.focus});return;}
    }
    if (key==='Return' && e.shiftKey && multiline(n) && !n?.keys?.includes?.('Shift+Return')) return;
    const explicitlyBound=Array.isArray(n?.keys) && (n.keys.includes(binding) || (e.shiftKey && n.keys.includes('Shift+'+binding)));
    const genericKey=(n?.keys===true || n?.interaction==='key' || n?.interaction==='drag') &&
        !Array.isArray(n?.keys) && ['Up','Down','Left','Right','Home','End','PageUp','PageDown','Escape','Return','Space','Ctrl+C'].includes(binding);
    if ((explicitlyBound || genericKey) && !(key==='Tab' && e.shiftKey)) {
        handle();send({type:'key',id:n.id,key:binding,shift:e.shiftKey,ctrl});return;
    }
    if (editable(n) && multiline(n) && !ctrl && !e.altKey && ['Up','Down','Home','End'].includes(key)) {
        const hit=painter.moveCaret(n.id,input.value,state.caret,state.caretUpstream,key,state.arrowColumn);
        if (hit) {
            handle();
            const anchor=e.shiftKey?state.anchor:hit.index;
            input.setSelectionRange(Math.min(anchor,hit.index),Math.max(anchor,hit.index),hit.index<anchor?'backward':'forward');
            selection();
            state.caretUpstream=hit.upstream;
            state.arrowColumn=hit.column;
            return;
        }
    }
    if(key==='Tab') {
        handle();
        if(n?.kind==='combobox' && n.expanded) send({type:'combo',id:n.id,action:'dismiss'});
        tab(e.shiftKey);return;
    }
    if(n?.kind==='radio' && ['Left','Right','Up','Down'].includes(key)) {
        handle();
        const group=scene.items.filter(i=>i.kind==='radio' && i.group===n.group && focusable(i));
        const delta=(key==='Up' || key===(n.rtl?'Right':'Left'))?-1:1;
        const target=group[(group.indexOf(n)+group.length+delta)%group.length];
        focus(target,true);
        document.getElementById(target.id)?.focus({preventScroll:true});
        primary(target);return;
    }
    if(n?.kind==='combobox' && ['Up','Down','Return','Escape'].includes(key)) {
        handle();
        if(key==='Escape' && !n.expanded) return;
        const action=key==='Escape'?'dismiss':!n.expanded?'open':key==='Up'?'previous':key==='Down'?'next':'confirm';
        send({type:'combo',id:n.id,action});return;
    }
    if(n?.maximum && ['Left','Right','Up','Down','Home','End','PageDown','PageUp'].includes(key)) {
        handle();
        const range=n.maximum, current=Number(value(n))||0;
        const change={Left:n.rtl?1:-1,Right:n.rtl?-1:1,Up:1,Down:-1,PageUp:Math.max(1,Math.floor(range/10)),
            PageDown:-Math.max(1,Math.floor(range/10)),Home:-current,End:range-current};
        updateValue(n,String(clamp(current+change[key],0,range)));return;
    }
    if(n?.action && !editable(n) && ['Space','Return'].includes(key)) {
        handle();if(!e.repeat) primary(n);return;
    }
    if((key==='PageDown' || key==='PageUp') && !editable(n)) {
        const p=scene.scrollPanes.find(p=>p.id===n?.pane) || scene.scrollPanes.find(p=>p.id==='gallery/body');
        if(p) {handle();scroll(p,(key==='PageUp'?-1:1)*p.h);return;}
    }
    if(editable(n) && !multiline(n) && key==='Return') handle();
}
input.addEventListener('keydown',keydown);
listen('keydown',keydown);
document.addEventListener('keydown', e=>{
    if (!scene || !(e.ctrlKey || e.metaKey) || e.key.toLowerCase()!=='k') return;
    const key=e.metaKey?'Cmd+K':'Ctrl+K';
    if (!scene?.windowKeys?.includes(key)) return;
    e.stopPropagation();
    keydown(e);
},{capture:true});
input.addEventListener('beforeinput',e=>{
    if(!multiline(find(editing)) && ['insertLineBreak','insertParagraph'].includes(e.inputType)) e.preventDefault();
});
document.addEventListener('fullscreenchange',()=>{
    if (scene?.windowChrome) send({type:'windowState',fullscreen:Boolean(document.fullscreenElement),maximized:false});
});
document.addEventListener('visibilitychange',()=>{
    if(document.hidden) clearTimeout(timer);
    else if(scene?.tick || scene?.wakeAfterMs) send({type:'tick'},'tick');
});
function resized() {
    const size=viewport(), signature=JSON.stringify(size);
    if (!scene || signature===lastViewport) return;
    lastViewport=signature;
    send({type:'viewport',...size},'viewport');
}
async function start() {
    const size=viewport();
    const boot={};
    window.dispatchEvent(new CustomEvent('petafab:boot',{detail:boot}));
    stageObserver=boot.observer;
    foilScene=await openGallery(options.get('story') || 'catalog',stageObserver);
    if (stopped) return foilScene.close();
    const first=await foilScene.dispatch({type:'viewport',...size});
    if (stopped) return;
    canvas.dataset.runtime='enki-wasm';
    canvas.dataset.execution=foilScene.execution;
    lastViewport=JSON.stringify(size);
    status.hidden=true;
    setupAnnouncements();
    setScene(first);
    // Explicit, page-local inspector. Serialize it with real input so it cannot
    // overtake a draft, stale binding, or in-flight projection.
    const inspect=options.get('inspect')==='1';
    if(inspect || stageObserver?.ready){
        const request=inspect=>(...args)=>new Promise((resolve,reject)=>{
            if(stopped) return reject(Error('Gallery closed'));
            send({inspect,args,resolve,reject});
        });
        const inspector=Object.freeze({
            describe:request('describe'),invoke:request('invoke'),inspectPin:request('inspectPin'),
            get revision(){return frames;},get backend(){return canvas.dataset.renderer;}
        });
        if(inspect) window.petafab=inspector;
        stageObserver?.ready?.(inspector);
    }
    viewportObserver.observe(canvas);
    window.addEventListener('resize',resized);
}
window.addEventListener('pagehide',e=>{
    if (!e.persisted) {
        stopped=true;
        clearTimeout(timer);
        viewportObserver.disconnect();
        painter?.destroy();
        foilScene?.close();
        cancelAnimationFrame(paintRequest);
        for(const {event} of queue.splice(0)) event.reject?.(Error('Gallery closed'));
    }
});
start().catch(fail);

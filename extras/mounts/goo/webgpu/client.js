import {readerHit,projectReader} from './wasm/prepared-scene.mjs';
import {openGallery} from './wasm/browser-scene.mjs';
import {createPainter,sliderInset} from './paint.js';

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
let pointerPosition;
let painter, scene, gesture, hover = '', frames = 0;
let drawing = false, dirty = false, editing = '', composing = false, stopped = false;
const motionPreference=matchMedia('(prefers-reduced-motion: reduce)');
motionPreference.addEventListener('change',()=>{if (scene?.watchMotionPreference) send({type:'motionPreference',reduced:motionPreference.matches});});
let timer, inFlight = false, lastViewport = '', modalOrigin = '', lastSelection = '';
const queue = [];
const offsets = new Map(), fractions = new Map();
const revisions = new Map();
const encoder = new TextEncoder();
const clamp = (n, lo, hi) => Math.max(lo, Math.min(hi, n));
const inside = (r,x,y) => foilScene.geometry.inside(x,y,r.x,r.y,r.w,r.h);
const rules=()=>foilScene.geometry;
const segmented=n=>!!n && rules().bindings.segmented.includes(n.kind);
function editable(n) {
    if (!n) return false;
    const k=rules(), b=k.bindings;
    return !!k.editable(b.edit.includes(n.kind),b.picker.includes(n.kind),n.searchable!==false,!!n.expanded);
}
const byId=new Map();
let indexedItems, hasModal=false;
let pendingFocus;
const find = id => pendingFocus && id===pendingFocus.field.id ? pendingFocus.field : indexedItems?.[byId.get(id)];
const multiline = n => n && (n.multiline || rules().bindings.document.includes(n.kind));
const focusable = n => n && !!rules().focusable(n.enabled!==false,!!n.action,editable(n));
const value = n => String(state.drafts.get(n.id) ?? n.value ?? '');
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
        const preview=previewPaint?.source===current?previewPaint:null;
        stageObserver?.paint?.(preview?.scene??current,state);
        painter.draw(state,preview?.patches);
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
function semantic(n) {
    const k=rules(), b=k.bindings, field=editable(n);
    if (!k.expose(n.tabStop!==false,b.exclusive.includes(n.kind),b.roving.includes(n.role),!!n.action,b.checked.includes(n.kind),field)) return;
    const index=name=>{const i=b.roles.indexOf(name);return i<0?b.roles.length:i};
    return b.roles[k.semantic(index(n.kind),index(n.role),field,b.silent.includes(n.interaction))-1];
}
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
    }
    // Retained rows can enter at either end. Keep DOM tab order identical
    // to the prepared order even after scrolling backwards or clearing a query.
    for (const [id,el] of proxies) if (!controls.has(id)) {
        el.remove();
        proxies.delete(id);
    }
    let cursor=accessibleChoices.firstElementChild;
    for (const [id,{at,role}] of controls) {
        const n=indexedItems[at];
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
        const tab=!!candidate(n);
        if (el.tabIndex!==(tab?0:-1)) el.tabIndex=tab?0:-1;
        if (el.disabled!==(n.enabled===false)) el.disabled=n.enabled===false;
        attribute(el,'role',role);
        attribute(el,'aria-label',role==='textbox'?n.label || n.placeholder || id:null);
        attribute(el,'aria-selected',role==='tab'?String(tab):null);
        attribute(el,'aria-pressed',typeof n.pressed==='boolean'?String(n.pressed):null);
        attribute(el,'aria-checked',rules().bindings.checked.includes(role)?n.value:null);
        attribute(el,'aria-valuemin',n.kind==='slider'?'0':null);
        attribute(el,'aria-valuemax',n.kind==='slider'?String(n.maximum):null);
        attribute(el,'aria-valuenow',n.kind==='slider'?n.value:null);
    }
    const fallback=hasModal && !accessibleChoices.contains(document.activeElement) && document.activeElement!==input;
    const focused=(current.focusTarget || fallback || restoringFocus) && state.focus;
    restoringFocus=false;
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
let phase=0, dismiss, armed;
const controls=new Map(), byPane=new Map();
function step(type,...facts) {
    const {bindings:b,step:advance}=rules();
    const [next,op,focus,close]=advance(b.events.indexOf(type),phase,...facts);
    phase=next;
    return {command:b.operations[op],focus,close};
}
function candidate(n,current,command) {
    const c=n.clip;
    const visible=!c || (n.x+n.w>c.x && n.y+n.h>c.y && n.x<c.x+c.w && n.y<c.y+c.h);
    const k=rules(), same=!!current?.group && current.kind===n.kind && current.group===n.group;
    return k.candidate(!!focusable(n),n.tabStop!==false,k.bindings.option.includes(n.kind),hasModal,!!n.modal,visible,
        same,current?.tabStop===false,command==='peer',command==='members',k.bindings.entry.includes(n.kind));
}
function indexScene(items) {
    indexedItems=items;
    hasModal=items.some(n=>n.modal);
    dismiss=undefined;
    byId.clear(); controls.clear();
    const order=new Uint32Array(items.length), patches=[];
    for (let at=0;at<items.length;at++) {
        const n=items[at];
        order[at]=n.paintAt??0xffffffff;
        if(n.moved || n.focusFor) patches.push(at);
        if (!byId.has(n.id)) byId.set(n.id,at);
        const closing=n.interaction===rules().dismiss;
        if (!rules().scope(hasModal,!!n.modal,closing)) continue;
        if (closing && n.enabled!==false) dismiss=n;
        if (focusable(n)||n.observeHover||n.interaction==='hover') order[at]|=1;
        if (hasModal && !n.modal) continue;
        const role=semantic(n);
        if (role) controls.set(n.id,{at,role});
    }
    painter.index(scene,byId,{order,patches});
}
function reconcile(next,wasModal) {
    const valid=n=>!!focusable(n) && !!rules().scope(hasModal,!!n.modal,false);
    const target=find(next.focusTarget), origin=find(modalOrigin), current=find(state.focus);
    const held=gesture?.item, live=held && indexedItems[byId.get(held.id)];
    const capture=live && rules().survives(live.enabled!==false,held.kind===live.kind,held.bindingId===live.bindingId,
        hasModal,!!live.modal,live.interaction===rules().dismiss);
    const mounted=gesture?.panes.some(p=>byPane.has(p.id) && rules().scope(hasModal,!!byPane.get(p.id).modal,false));
    const {command}=step('project',!!capture,typeof next.focusTarget==='string',valid(target),
        wasModal&&!hasModal,valid(origin),valid(current),hasModal,!!mounted);
    if (gesture && !phase) detachPointer();
    if (!hasModal) modalOrigin='';
    if (pendingFocus) return pendingFocus.field;
    switch(command) {
        case 'target': return target;
        case 'restore': return origin;
        case 'retain': return current;
        case 'first': return indexedItems.find(n=>candidate(n));
    }
}
let restoringFocus=false;
function setScene(next,event) {
    stageObserver?.projection?.(next,event);
    const wasModal=hasModal, oldPage=scene?.page, watchedMotion=scene?.watchMotionPreference;
    if (previewPaint?.source!==next) previewPaint=undefined;
    scene=next;
    if (!Array.isArray(next.items)) throw new Error('Foil returned no prepared items.');
    if (next.items!==indexedItems) {
        // A translated batch keeps the same control and command ordinals.
        if (painter.slide(next)) indexedItems=next.items;
        else indexScene(next.items);
    }
    byPane.clear();
    for (const pane of next.scrollPanes||[]) {
        if (!pane.id || byPane.has(pane.id)) throw Error('Missing or duplicate pane ID '+pane.id);
        if (pane.parent && !byPane.has(pane.parent)) throw Error('Unknown parent pane '+pane.parent);
        byPane.set(pane.id,pane);
    }
    for (const id of fractions.keys()) if (!byPane.has(id)) fractions.delete(id);
    if (oldPage && scene.page !== oldPage) {
        const pendingId=pendingFocus?.field.id;
        const draft=state.drafts.get(pendingId);
        state.drafts.clear();
        if (draft!==undefined) state.drafts.set(pendingId,draft);
        offsets.clear(); fractions.clear();
        hover = '';
        state.hover = '';
    }
    if (pointerPosition && !gesture) updatePointerPaint(hit(pointerPosition.x,pointerPosition.y));
    if (!wasModal && hasModal) modalOrigin = state.focus;
    restoringFocus ||= wasModal && !hasModal;
    if (pendingFocus && pendingFocus.event===event) {
        const {field,revision}=pendingFocus;
        if (revisions.get(field.id)===revision) state.drafts.delete(field.id);
        pendingFocus=undefined;
    }
    focus(reconcile(next,wasModal),false);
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
            stageObserver?.dispatch?.(event);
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
    const k=rules(), tail=segmented(find(editing));
    if (!composing && tail && input.selectionStart!==input.value.length) {
        const end=k.endpoint(input.selectionStart,input.value.length,tail);
        input.setSelectionRange(end,end);
    }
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
    if (changed) armed=undefined;
    if (composing && (changed || n?.readOnly || n?.readonly || scene.inputsLocked)) {
        composing=false;
        state.preedit=undefined;
        input.blur();
    }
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
        const r=canvas.getBoundingClientRect();
        input.style.left = clamp(r.left+n.x+8, r.left, r.right-2)+'px';
        input.style.top = clamp(r.top+n.y+8, r.top, r.bottom-2)+'px';
        input.readOnly = !!(n.readOnly || n.readonly || scene.inputsLocked);
        input.setAttribute('aria-label', n.label || n.placeholder || n.id);
        if (input.value !== text && !composing) {
            const start = input.selectionStart, end = input.selectionEnd, direction = input.selectionDirection;
            input.value = text;
            if (!changed) input.setSelectionRange(start,end,direction);
        }
        if (changed || !wasEditing) {
            input.focus({preventScroll:true});
            const at=rules().focusAt(text.length,n.kind==='textarea' && n.style==='base');
            input.setSelectionRange(at,at);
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
    if (!n) return;
    if (composing) {
        // The device owns this preview. Only compositionend may publish it to Foil.
        state.preedit=input.value;
        selection();
        draw();
        return;
    }
    const before=value(n);
    let after=input.value;
    const cells=rules().cells(segmented(n),n.otpCells??0);
    if (before!==after && (cells || n.inputPattern || n.inputFraction!=null)) {
        const edit=painter.formatEdit(after,input.selectionEnd,n.inputPattern??'',n.inputFraction??-1,
            rules().capacity(cells,before.length,after.length));
        after=edit?.value??before;
        if (input.value!==after) input.value=after;
        if (edit) input.setSelectionRange(edit.caret,edit.caret);
        else setRange(state.anchor,state.caret);
    }
    selection();
    if (before === after) return;
    let extra = {};
    if (n.detailedInput) {
        let start=0, oldEnd=before.length, newEnd=after.length;
        // Two different emoji can share either surrogate. Keep both edges on scalar boundaries.
        while (start<oldEnd && start<newEnd && before.codePointAt(start)===after.codePointAt(start))
            start+=before.codePointAt(start)>0xffff?2:1;
        while (oldEnd>start && newEnd>start && before[oldEnd-1]===after[newEnd-1]) { oldEnd--; newEnd--; }
        if (oldEnd && before.codePointAt(oldEnd-1)>0xffff) oldEnd++;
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
input.addEventListener('compositionstart', () => { composing=!!editing && !input.readOnly; });
input.addEventListener('compositionend', () => {
    if (!composing) return;
    composing=false;
    state.preedit=undefined;
    commitText();
    draw();
});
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
function hit(x,y) {return indexedItems?.[painter.pick(x,y)];}
function point(e) {
    const r=canvas.getBoundingClientRect();
    return {x:e.clientX-r.left,y:e.clientY-r.top};
}
function updatePointerPaint(n,immediate=false) {
    const k=rules(), cursor=k.cursor(!!editable(n),!!n?.textSelection,n?.interaction==='drag',!!n?.action);
    const style=cursor===2 && n?.cursor || k.bindings.cursors[cursor];
    if (canvas.style.cursor!==style) canvas.style.cursor=style;
    const id=n?.enabled!==false && (n?.hoverFill || n?.hoverInk) ? n.id : '';
    if (id===state.hover) return;
    state.hover=id;
    draw(immediate);
}
function setCaret(n,x,y,extend=false) {
    state.arrowColumn=undefined;
    const clip=n.clip;
    const top=clip?Math.max(n.y,clip.y):n.y, bottom=clip?Math.min(n.y+n.h,clip.y+clip.h):n.y+n.h;
    const hit=painter.caretHit(n.id,x,y,{y:top,h:bottom-top});
    // Only select stops in the painted frame. A field without a run
    // (for example a segmented OTP input) keeps its focused caret.
    if (hit) applyCaret(hit,extend);
}
function setRange(anchor,pos) {
    input.setSelectionRange(Math.min(pos,anchor),Math.max(pos,anchor),pos<anchor?'backward':'forward');
}
function applyCaret(hit,extend,direction=0) {
    const n=find(editing), k=rules(), text=input.value;
    let pos=k.endpoint(hit.index,text.length,segmented(n));
    if (n?.annotations?.length) {
        const byte=byteIndex(text,pos);
        for (const span of n.annotations) if(span.kind==='token') {
            const adjusted=k.tokenEdge(byte,span.begin,span.end,direction);
            if(adjusted!==byte) {
                pos=new TextDecoder().decode(encoder.encode(text).subarray(0,adjusted)).length;
                break;
            }
        }
    }
    setRange(k.anchor(state.anchor,pos,extend),pos);
    selection();
    state.caretUpstream=hit.upstream;
    state.arrowColumn=hit.column;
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
    const distance=rules().edge(p.y,top,bottom);
    if (!distance || !multiline(n)) return;
    function advance() {
        if (gesture!==g || !painter.scrollField(n.id,Math.sign(distance))) return;
        setCaret(n,p.x,p.y,true);
        selectionTimer=setTimeout(advance,rules().delay(Math.abs(distance)));
    }
    selectionTimer=setTimeout(advance,50);
}
function primary(n) {
    if (!n || n.enabled===false) return;
    const k=rules(),on=value(n)==='true';
    const command=k.press(n.interaction===k.dismiss,k.bindings.picker.includes(n.kind),!!n.activateOnClick,
        k.bindings.toggle.includes(n.kind),k.bindings.exclusive.includes(n.kind),on);
    switch(k.bindings.press[command]) {
        case 'activate': send({type:'activate',id:n.id});break;
        case 'open': send({type:'combo',id:n.id,action:'open'});break;
        case 'enable': updateValue(n,'true');break;
        case 'disable': updateValue(n,'false');break;
        case 'dismiss': send({type:'dismiss',id:n.id,focus:state.focus});break;
    }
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
function previewReader(n,p,g,immediate=false) {
    if (!g.readerAnchor || !n?.readerGeometry) return false;
    const next=projectReader(foilScene.geometry,scene,n,p,g,previewPaint);
    if (!next) return false;
    if (previewPaint!==next) {
        previewPaint=next;
        draw(immediate);
    }
    return true;
}
// A raw sample may precede pointermove by a full refresh. Preview only the
// paint here. Coalesced moves still own Foil events and edge scrolling.
function samplePointer(e) {
    if (!scene || e.pointerType==='touch') return;
    const g=gesture;
    if (!g) {
        if (e.buttons || phase) return;
        pointerPosition=point(e);
        updatePointerPaint(hit(pointerPosition.x,pointerPosition.y),true);
        return;
    }
    if (!g.readerAnchor || g.pointer!==e.pointerId || g.sampled || g.readerEdge) return;
    const n=find(g.item.id), before=previewPaint;
    if (!n?.readerGeometry) return;
    const p=point(e);
    if (previewReader(n,p,g,true) && previewPaint!==before) {
        g.readerPoint=p;
        g.sampled=true;
        requestAnimationFrame(()=>{g.sampled=false;});
    }
}
function moveReader(g,p) {
    g.readerPoint=p;
    if (g.readerBegin && !g.readerAnchor) return;
    if (previewReader(find(g.item.id),p,g)) return;
    previewPaint=undefined;
    const ev=dragEvent(g,p,'move');
    const n=find(g.item.id);
    if (!n) return;
    const edge=rules().readerEdge(ev.y,n.dragTopEdge||0,n.h-(n.dragBottomEdge||0));
    const coalesce=n.latestDrag && (g.readerEdge??0)===edge;
    g.readerEdge=edge;
    send(ev,coalesce?'drag/'+n.id:'');
}
function slide(n,p) {
    const k=foilScene.geometry, inset=sliderInset(k,n);
    const v=String(k.track(p.x,n.x+inset,n.x+n.w-inset,!!n.rtl,n.maximum));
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
        if (gesture) contact({type:'pointercancel',pointerId:gesture.pointer});
        viewportObserver.disconnect();
        painter.destroy();
        canvas.replaceWith(next.canvas);
        painter=next;
        canvas=next.canvas;
        if(scene) indexScene(scene.items);
        for(const args of surfaceEvents) canvas.addEventListener(...args);
        viewportObserver.observe(canvas);
        if(focused) canvas.focus({preventScroll:true});
        title();
        draw();
    } catch(error) { fail(error); }
    finally { recovering=false; }
}
listen('goobase-device-lost',event=>recover(event.detail));
function detachPointer() {
    const id=gesture?.pointer;
    gesture=undefined;
    clearTimeout(selectionTimer);
    state.pressed='';
    if (id!=null && canvas.hasPointerCapture(id)) canvas.releasePointerCapture(id);
}
function contact(e) {
    if (!scene || (e.type==='pointerdown' && e.button!==0)) return;
    const p=point(e), owner=gesture?.pointer===e.pointerId, touch=e.pointerType==='touch';
    let g=gesture, n=g?.item, command;
    if (e.type==='pointerdown') {
        e.preventDefault();
        const prior=find(state.focus);
        n=hit(p.x,p.y);
        const panes=touch?panesAt(p):[];
        const k=rules(), b=k.bindings;
        const edge=step('down',!!n,n?.interaction==='drag',!!n?.textSelection,!!n?.maximum,!!editable(n),
            !!panes.length,k.keep(b.option.includes(n?.kind),b.keepFocus.includes(n?.interaction)),
            k.outside(b.picker.includes(prior?.kind),!!prior?.expanded,n?.id===prior?.id,n?.group===prior?.id));
        if (g) return;
        if (edge.close) send({type:'combo',id:prior.id,action:'dismiss'});
        if (edge.focus) {
            if (!editable(n)) (proxies.get(n?.id)||canvas).focus({preventScroll:true});
            focus(n,false,true);
        }
        state.keyboard=false;
        if (!phase) return draw();
        command=edge.command;
        gesture=g={pointer:e.pointerId,item:n,start:p,last:p,panes,extend:prior===n && e.shiftKey,
            vertical:panes.some(i=>!i.horizontal && i.maxOffset>0),horizontal:panes.some(i=>i.horizontal && i.maxOffset>0)};
        state.pressed=n?.id || '';
        canvas.setPointerCapture(e.pointerId);
        draw();
    } else if (e.type==='pointermove') {
        command=step('motion',owner,Math.abs(p.x-g?.start.x),Math.abs(p.y-g?.start.y),!!g?.vertical,!!g?.horizontal,touch).command;
    } else {
        const cancel=e.type!=='pointerup';
        command=step('release',owner,cancel,!!n && !cancel && hit(p.x,p.y)?.id===n.id,p.x!==g?.start.x||p.y!==g?.start.y).command;
        if (!owner) return;
        detachPointer();
        draw();
    }
    switch(command) {
        case 'hover': {
            pointerPosition=p;
            const item=hit(p.x,p.y);
            updatePointerPaint(item,true);
            const next=item && rules().hover(!!item.observeHover,item.interaction==='hover',!!item.paintOnlyHover)?item.id:'';
            if (hover && next!==hover) send({type:'hover',id:hover,inside:false});
            if (next && (next!==hover || item.hoverMotion))
                send({type:'hover',id:next,inside:true,x:p.x-item.x,y:p.y-item.y},'hover/'+next);
            hover=next;break;
        }
        case 'vertical': case 'horizontal': {
            if (state.pressed) {state.pressed='';draw();}
            const x=command==='horizontal';
            scrollAt(g.panes,x,x?g.last.x-p.x:g.last.y-p.y,0);
            g.last=p;break;
        }
        case 'drag': case 'read': {
            if (e.type==='pointermove') {
                if (command==='read') moveReader(g,p);
                else send(dragEvent(g,p,'move'),'drag/'+n.id);
                break;
            }
            const begin=dragEvent(g,p,'begin');
            if (command==='read') {
                g.readerBegin=begin;
                g.readerAnchor=n.readerGeometry && readerHit(rules(),n,p);
                if (g.readerAnchor) previewReader(n,p,g);
                else previewPaint=undefined;
            }
            send(begin);break;
        }
        case 'complete': case 'cancel':
            if (command==='complete' && g.readerBegin && previewReader(find(n.id),p,g)) finishedReaderStarts.add(g.readerBegin);
            send(dragEvent(g,e.type==='pointerup'?p:g.start,command==='cancel'?'cancel':'end'));break;
        case 'activate': primary(find(n.id));break;
        case 'slide': slide(find(n.id)||n,p);break;
        case 'select':
            if (e.type==='pointermove') return dragCaret(g,p);
            setCaret(find(n.id)||n,p.x,p.y,e.type==='pointerup'||g.extend);
            if (e.type==='pointerdown' && e.detail>=2 && !g.extend && n.annotations?.length) {
                const pos=byteIndex(input.value,state.caret);
                const mark=n.annotations.find(a=>a.kind==='token' && a.begin<=pos && pos<a.end);
                if (mark) send({type:'activate-token',id:n.id,begin:mark.begin,end:mark.end});
            }
            break;
    }
}
for (const type of ['pointerdown','pointermove','pointerup','pointercancel','lostpointercapture']) listen(type,contact);
listen('pointerrawupdate',samplePointer,{passive:true});
listen('pointerleave', () => {
    pointerPosition=undefined;
    updatePointerPaint(undefined);
    if (!gesture && hover) { send({type:'hover',id:hover,inside:false}); hover=''; }
});
window.addEventListener('blur',()=>{
    if (!scene) return;
    armed=undefined;
    const n=find(state.focus);
    if (gesture) contact({type:'pointercancel',pointerId:gesture.pointer});
    const {command}=step('blur',rules().bindings.picker.includes(n?.kind) && !!n.expanded,!!dismiss?.dismissOnBlur);
    if (command==='closeCombo') send({type:'combo',id:n.id,action:'dismiss'});
    if (command==='dismiss') send({type:'dismiss',id:dismiss.id,focus:state.focus});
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
function scroll(p,delta,horizontal=false) {
    const k=rules(), old=offsets.get(p.id)??p.offset??0, position=old+(fractions.get(p.id)??0);
    const target=k.travel(position,delta,p.maxOffset,!!p.horizontal===horizontal,hasModal,!!p.modal);
    if (target===position) return false;
    const offset=k.scroll(target,0,p.maxOffset);
    fractions.set(p.id,target-offset);
    if (offset===old) return true;
    offsets.set(p.id,offset);
    send({type:'scroll',id:p.id,offset},'scroll/'+p.id);
    return true;
}
function panesAt({x,y}) {
    return (scene.scrollPanes||[]).filter(n=>rules().scope(hasModal,!!n.modal,false)&&inside(n,x,y)).reverse();
}
function scrollAt(panes,horizontal,delta,mode) {
    const first=panes.find(p=>!!p.horizontal===horizontal);
    for (let pane=first && byPane.get(first.id);pane;pane=byPane.get(pane.parent)) {
        if (scroll(pane,rules().wheel(delta,mode,pane.lineStep||24,horizontal?pane.w:pane.h),horizontal)) return;
    }
}
listen('wheel',e=>{
    if (!scene || e.ctrlKey) return;
    e.preventDefault();
    const x=!!rules().wheelAxis(Math.abs(e.deltaX),Math.abs(e.deltaY),e.shiftKey);
    scrollAt(panesAt(point(e)),x,x?e.deltaX||e.deltaY:e.deltaY,e.deltaMode);
},{passive:false});
function navigate(command,backwards) {
    // A key can arrive after projection but before the next animation frame.
    syncAccessibleControls(scene);
    const current=find(state.focus), k=rules(), items=indexedItems;
    let pos=byId.get(state.focus)??-1;
    if (pos<0) pos=backwards?0:items.length-1;
    for (let left=items.length;left;left--) {
        const n=items[pos=k.cycle(pos,backwards,items.length)];
        const action=candidate(n,current,command);
        if (!action) continue;
        focus(n,true);
        if (!editable(n)) proxies.get(n.id)?.focus({preventScroll:true});
        if (action===2) primary(n);
        return;
    }
}
const graphemes=new Intl.Segmenter(undefined,{granularity:'grapheme'});
function editKey(e,n,key,ctrl) {
    if(!editing || n?.id!==editing || composing || e.isComposing || e.altKey) return;
    const k=rules(), b=k.bindings;
    const index=b.editKeys.indexOf(key.length===1?key.toUpperCase():key);
    const action=b.edits[k.editKey(index<0?b.editKeys.length:index,ctrl,segmented(n))];
    if(action==='block') { e.preventDefault();return; }
    if(ctrl || action==='device') return;
    const text=input.value;
    if(action==='start'||action==='end'){
        e.preventDefault();
        applyCaret({index:action==='start'?0:text.length},e.shiftKey);
    } else if(action==='left'||action==='right') {
        // Native bidi navigation of the device textarea supplies visual stops.
        if(n.rtl || /[\u0590-\u08ff]/u.test(text)) return;
        e.preventDefault();
        const right=action==='right', at=state.caret;
        const step=graphemes.segment(text).containing(right?at:at-1);
        const adjacent=step?step.index+(right?step.segment.length:0):at;
        const index=k.horizontal(input.selectionStart,input.selectionEnd,right,e.shiftKey,adjacent);
        applyCaret({index},e.shiftKey,right?2:1);
    }
}
const keys={Enter:'Return',' ':'Space',ArrowDown:'Down',ArrowUp:'Up',ArrowLeft:'Left',ArrowRight:'Right'};
function keydown(e) {
    if (!scene) return;
    const k=rules(), bindings=k.bindings, n=find(state.focus);
    const key=keys[e.key]||e.key, ctrl=e.ctrlKey||e.metaKey;
    const chord=(ctrl||e.altKey) && e.key.length===1 &&
        [e.metaKey?'Cmd':'',e.ctrlKey?'Ctrl':'',e.altKey?'Alt':'',e.shiftKey?'Shift':'',e.key.toUpperCase()].filter(Boolean).join('+');
    const binding=ctrl && e.key.length===1 ? 'Ctrl+'+(e.shiftKey?'Shift+':'')+e.key.toUpperCase() : key;
    const bound=Array.isArray(n?.keys) ? n.keys.includes(binding)||(e.shiftKey&&n.keys.includes('Shift+'+binding)) :
        (n?.keys===true || n?.interaction==='key' || n?.interaction==='drag') && bindings.generic.includes(binding) && (key!=='Escape'||!dismiss);
    const arrow=bindings.controls.indexOf(key);
    const {command,focus:ring,close}=step('key',arrow<0?bindings.controls.length:arrow,bound,e.shiftKey,ctrl||e.altKey,
        composing||e.isComposing||e.key==='Process',bindings.exclusive.includes(n?.kind),bindings.picker.includes(n?.kind),!!n?.maximum,
        !!editable(n),!!multiline(n),!!n?.action,e.repeat,!!chord && !!scene.windowKeys?.includes(chord),bindings.toggle.includes(n?.kind),
        bindings.entry.includes(n?.kind),!!n?.expanded);
    if (ring && !state.keyboard) {state.keyboard=true;draw();}
    if (command==='device') return editKey(e,n,key,ctrl);
    if (command==='dismiss'&&!dismiss) return;
    e.preventDefault();
    if (binding==='Ctrl+C' && previewPaint && gesture?.readerPoint) send(dragEvent(gesture,gesture.readerPoint,'move'));
    switch(command) {
        case 'arm': armed={key:e.code||e.key,id:n.id};break;
        case 'window': {
            const event={type:'window-key',key:chord,focus:state.focus}, hint=scene.windowTextFocus?.[chord];
            if (hint) {
                // Preserve typing received before a worker acknowledges the shortcut.
                const field={kind:'input',action:true,x:0,y:0,...find(hint.id),...hint};
                const revision=(revisions.get(field.id)||0)+1;
                revisions.set(field.id,revision);
                state.drafts.set(field.id,field.value);
                pendingFocus={event,field,revision};
                focus(field,true,true);
            }
            send(event);break;
        }
        case 'dismiss': send({type:'dismiss',id:dismiss.id,focus:state.focus});break;
        case 'binding': send({type:'key',id:n.id,key:binding,shift:e.shiftKey,ctrl});break;
        case 'tab': case 'peer': case 'members':
            if (close) send({type:'combo',id:n.id,action:'dismiss'});
            navigate(command,command==='tab'?e.shiftKey:!k.direction(arrow,!!n?.rtl));break;
        case 'move': {
            const hit=painter.moveCaret(n.id,input.value,state.caret,state.caretUpstream,arrow,state.arrowColumn);
            if (hit) applyCaret(hit,e.shiftKey);
            break;
        }
        case 'combo': {
            const action=k.combo(arrow,!!n.expanded);
            if (action) send({type:'combo',id:n.id,action:bindings.actions[action]});
            break;
        }
        case 'adjust': updateValue(n,String(k.adjust(arrow,Number(value(n))||0,!!n.rtl,n.maximum)));break;
        case 'activate': primary(n);break;
        case 'next': case 'previous': {
            const pane=byPane.get(n?.pane)||byPane.get(k.body);
            if (pane && k.scope(hasModal,!!pane.modal,false)) scroll(pane,command==='previous'?-pane.h:pane.h);
            break;
        }
    }
}
document.addEventListener('keydown',e=>{
    if (e.target===input || e.target===canvas ||
        (accessibleChoices?.contains(e.target) && (e.key!=='Tab' || hasModal)) ||
        (scene?.windowKeys?.length && (e.metaKey || e.ctrlKey || e.altKey))) keydown(e);
});
document.addEventListener('keyup',e=>{
    if (!armed) return;
    const match=armed.key===(e.code||e.key), n=find(armed.id);
    const {command}=step('keyUp',match,state.focus===armed.id && !!focusable(n),composing||e.isComposing);
    if (match) armed=undefined;
    if (command==='activate') { e.preventDefault(); primary(n); }
});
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
            get display(){return painter.displayStats();},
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

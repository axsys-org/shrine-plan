// A native selection is measured in UTF-16 units. The stage transports UTF-8
// byte gaps, always preserving the direction of a backward selection.
const encoder=new TextEncoder();
const decoder=new TextDecoder();
function nativeRange({value,anchor,caret}) {
    const bytes=encoder.encode(value);
    const units=i=>decoder.decode(bytes.subarray(0,Math.max(0,i))).length;
    const a=units(anchor??caret??bytes.length),b=units(caret??bytes.length);
    return [Math.min(a,b),Math.max(a,b),a>b?'backward':'forward'];
}

export function connect(canvas,send,signal,origin) {
    const listen=(target,name,fn,options={})=>target.addEventListener(name,fn,{signal,...options});
    const modifiers=e=>({shift:e.shiftKey,ctrl:e.ctrlKey,alt:e.altKey,meta:e.metaKey});
    const captures=new Set();
    let input,model,composing=false,committed;
    const ownsText=()=>input && document.activeElement===input;
    const key=(name,mods={})=>send({op:'key',key:name,device:'keyboard',...mods});
    const text=(op,value='')=>send({op,key:value.replaceAll('\0',''),device:'keyboard'});
    function syncText() {
        if(!input || composing) return;
        const value=model.value??'';
        if(input.value!==value) input.value=value;
        const [a,b,direction]=nativeRange(model);
        if(input.selectionStart!==a || input.selectionEnd!==b ||
            (a!==b && input.selectionDirection!==direction)) input.setSelectionRange(a,b,direction);
    }
    function selection() {
        if(!ownsText() || composing || model.value!==input.value) return;
        const gap=i=>encoder.encode(input.value.slice(0,i)).length;
        const a=gap(input.selectionStart),b=gap(input.selectionEnd);
        const backward=input.selectionDirection==='backward';
        const x=backward?b:a,y=backward?a:b;
        if(x!==model.anchor || y!==model.caret) send({op:'selection',key:input.id,x,y,device:'keyboard'});
    }
    function update(reply,target,op) {
        if(reply.textInput===undefined) return;
        if(input!==target) {
            composing=false;
            committed=undefined;
            if(ownsText()) input.blur();
            input=target;
            model=undefined;
        }
        if(!target || target.disabled) return;
        const next=reply.textInput===true?{value:'',anchor:0,caret:0}:reply.textInput;
        const prior=model;
        model=next;
        if(!prior || prior.value!==next.value || prior.anchor!==next.anchor || prior.caret!==next.caret)
            syncText();
        const {left,top}=origin();
        input.style.left=(left+(next.x??0))+'px';
        input.style.top=(top+(next.y??0))+'px';
        input.style.height=Math.max(1,next.h??1)+'px';
        if(!ownsText() && (!prior || ['down','up','focus','activate','key','resume'].includes(op)))
            input.focus({preventScroll:true});
    }
    function cancel() {
        committed=undefined;
        composing=false;
        for(const pointer of captures) {
            if(canvas.hasPointerCapture(pointer)) canvas.releasePointerCapture(pointer);
        }
        captures.clear();
        send({op:'cancel'});
        syncText();
    }
    for(const op of ['down','move','up','cancel','leave','enter']) {
        listen(canvas,'pointer'+op,e=>{
            const {left,top}=origin();
            if(op==='up' || op==='cancel') captures.delete(e.pointerId);
            const reply=send({op,x:e.clientX-left,y:e.clientY-top,device:e.pointerType,pointer:e.pointerId,
                buttons:e.buttons,pressure:e.pressure,secondary:!e.isPrimary,other:e.button>0,...modifiers(e)});
            if(reply.capture && op==='down') {
                canvas.setPointerCapture(e.pointerId);
                captures.add(e.pointerId);
            }
            if(reply.consume || (op==='down' && ownsText())) e.preventDefault();
        });
    }
    listen(canvas,'lostpointercapture',e=>{
        if(captures.delete(e.pointerId)) send({op:'cancel',pointer:e.pointerId,device:e.pointerType});
    });
    listen(canvas,'wheel',e=>{
        const reply=send({op:'wheel',x:Math.max(0,e.deltaY),y:Math.max(0,-e.deltaY),
            key:String(e.deltaMode),...modifiers(e)});
        if(reply.consume) e.preventDefault();
    },{passive:false});
    for(const op of ['key','keyup']) listen(window,op==='key'?'keydown':op,e=>{
        const editing=ownsText();
        if(editing) {
            if(op==='key') committed=undefined;
            if(e.isComposing || composing || e.keyCode===229) return;
            // Let the operating system produce a text edit or a clipboard event.
            // Some layouts use AltGraph (reported as Ctrl+Alt) for printable keys.
            const command=(e.ctrlKey || e.metaKey) && !e.getModifierState('AltGraph');
            if((!command && (Array.from(e.key).length===1 || e.key==='Dead')) ||
                (command && ['c','v','x'].includes(e.key.toLowerCase()))) return;
        }
        const reply=send({op,key:e.key,device:'keyboard',...modifiers(e)});
        if(!input && reply.focus) document.body.focus({preventScroll:true});
        if(reply.consume || (editing && ['Backspace','Delete','Enter'].includes(e.key))) e.preventDefault();
    });
    // The IME must be able to edit its own transient text in the focused
    // textarea. Only one committed insertion reaches Foil.
    listen(document,'selectionchange',selection);
    listen(document,'compositionstart',e=>{
        if(e.target!==input) return;
        committed=undefined;
        selection();
        composing=true;
        text('compositionstart');
    });
    listen(document,'compositionupdate',e=>{
        if(e.target===input && composing) text('compositionupdate',e.data??'');
    });
    listen(document,'compositionend',e=>{
        if(e.target!==input || !composing) return;
        composing=false;
        const value=e.data??'';
        text('compositionend');
        if(value) {
            committed=value;
            text('beforeinput',value);
            // Some IMEs also issue a final insertion in the same edit.
            setTimeout(()=>{committed=undefined;},0);
        }
        syncText();
    });
    listen(document,'paste',e=>{
        if(e.target!==input || composing || !e.clipboardData) return;
        e.preventDefault();
        selection();
        const value=e.clipboardData.getData('text/plain');
        if(value) text('beforeinput',value.replace(/\r\n?/g,'\n'));
    });
    listen(document,'beforeinput',e=>{
        if(e.target!==input || composing || e.isComposing) return;
        if(e.cancelable) e.preventDefault();
        const {inputType:kind,data}=e;
        if(kind==='insertFromComposition' || kind==='insertCompositionText' ||
            (committed!==undefined && data===committed)) {
            committed=undefined;
            return;
        }
        selection();
        switch(kind) {
        case 'insertLineBreak': case 'insertParagraph': key('Enter');break;
        case 'historyUndo': key('z',{ctrl:true});break;
        case 'historyRedo': key('y',{ctrl:true});break;
        case 'deleteWordBackward': key('Backspace',{ctrl:true});break;
        case 'deleteWordForward': key('Delete',{ctrl:true});break;
        case 'deleteContentBackward': key('Backspace');break;
        default:
            if(kind.startsWith('delete')) key('Delete');
            else if(data) text('beforeinput',data);
        }
    });
    listen(document,'input',e=>{
        // A few mobile input methods send a non-cancelable edit. Foil still owns
        // the committed value and may reject or normalize that edit.
        if(e.target===input && !e.isComposing) syncText();
    });
    listen(window,'blur',cancel);
    signal.addEventListener('abort',()=>{
        for(const pointer of captures) {
            if(canvas.hasPointerCapture(pointer)) canvas.releasePointerCapture(pointer);
        }
        captures.clear();
        input=undefined;
    },{once:true});
    return {update,cancel};
}

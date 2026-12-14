// Controls are semantic peers of the painted nodes. A focused textbox also
// owns the platform IME, clipboard and accessibility selection.
export function accessibilityBridge(mirror,send,signal) {
    const bindings=new Map();
    let focused, fallback;
    function create(id,edit) {
        const b=document.createElement(edit?'textarea':'button');
        if(id) b.id=id;
        b.tabIndex=-1;
        if(edit) {
            b.spellcheck=false;
            b.autocomplete='off';
            b.autocapitalize='off';
        } else {
            b.addEventListener('click',()=>{if(!b.disabled) send({op:'activate',key:id});},{signal});
        }
        b.addEventListener('focus',()=>{
            if(id && focused!==id && !b.disabled) send({op:'focus',key:id});
        },{signal});
        mirror.append(b);
        return b;
    }
    function attr(b,name,value) {
        if(value==null) b.removeAttribute(name);
        else if(b.getAttribute(name)!==String(value)) b.setAttribute(name,value);
    }
    return function accessibility({controls,focus,textInput}) {
        focused=focus;
        if(controls) {
            const ids=new Set(controls.map(k=>k.id));
            for(const [id,b] of bindings) if(!ids.has(id)) {
                b.remove();
                bindings.delete(id);
            }
            let previous;
            for(const k of controls) {
                const edit=k.role==='textbox';
                let b=bindings.get(k.id);
                if(!b || edit!==(b instanceof HTMLTextAreaElement)) {
                    b?.remove();
                    b=create(k.id,edit);
                    bindings.set(k.id,b);
                }
                // Preserve reading order after a list reorder without detaching
                // a focused input on ordinary paint updates.
                const position=previous?previous.nextSibling:mirror.firstChild;
                if(position!==b) mirror.insertBefore(b,position);
                previous=b;
                const disabled=k.enabled===false || !!k.disabled;
                if(b.disabled!==disabled) b.disabled=disabled;
                attr(b,'aria-label',k.label);
                if(edit) {
                    if(k.id!==focus && typeof k.value==='string' && b.value!==k.value) b.value=k.value;
                    if(b.readOnly!==!!k.readOnly) b.readOnly=!!k.readOnly;
                    continue;
                }
                const role=k.role??(k.maximum!==undefined?'slider':null);
                attr(b,'role',role);
                attr(b,'aria-pressed',k.pressed);
                attr(b,'aria-checked',k.checked);
                attr(b,'aria-expanded',k.expanded);
                attr(b,'aria-selected',k.selected);
                attr(b,'aria-valuemin',k.minimum);
                attr(b,'aria-valuemax',k.maximum);
                attr(b,'aria-valuenow',k.maximum!==undefined?k.value:null);
            }
        }
        if(fallback && textInput===false) {
            fallback.remove();
            fallback=null;
        }
        const target=focus && bindings.get(focus);
        attr(document.body,'aria-activedescendant',target && !textInput?focus:null);
        if(!textInput) return;
        if(target instanceof HTMLTextAreaElement) return target;
        fallback??=create('',true);
        attr(fallback,'aria-label',textInput.label || document.title);
        return fallback;
    };
}

// Encode vocabulary only. User text, geometry and session tokens stay out
// of the policy query. A missing ID has zero addressable bindings.
function facts(c,count) {
    const flags=['disabled','hidden','readOnly','sensitive','masked','password','secure','notifyTabFocus']
        .filter(name=>c[name]);
    if(c.enabled===false) flags.push('disabled');
    if(c.interaction==='dismiss') flags.push('dismiss');
    if(c.inputType==='bool'||c.inputType==='nat') flags.push(c.inputType);
    if(c.actions!=null) flags.push('declared');
    const cells=[c.kind??'',flags.join(' ')||'-',...c.actions??[]];
    if(cells.some(v=>typeof v!=='string' || /[\0\t\n]/.test(v)))
        throw Error('Invalid surface vocabulary');
    return [c.id?count:0,...cells].join('\t');
}

export function createReflection(query,resolve,perform) {
    const session=crypto.getRandomValues(new Uint32Array(4)).join('-');
    let revision=0, view, policy;
    const ask=(source,...args)=>query(source,'@surface',session,String(revision),...args);
    function describe() {
        if(!view) {
            const model=resolve();
            if(!model) throw Error('Stage is inactive');
            const counts=new Map();
            for(const {id} of model.controls) counts.set(id,(counts.get(id)??0)+1);
            const keys=model.controls.map(c=>facts(c,counts.get(c.id)));
            // Reuse rules across identical controls. Rebind data and tickets
            // from the committed frame. Never retain the caller's copy.
            const kinds=[...new Set(keys)],source=kinds.join('\n');
            if(policy?.source!==source) {
                const grants=ask(source,'','','','','');
                if(!Array.isArray(grants)||grants.length!==kinds.length)
                    throw Error('Missing Foil reflection entry. Rebuild this stage.');
                policy={source,byKind:new Map(kinds.map((key,i)=>[key,grants[i]]))};
            }
            const controls=model.controls.map((c,i)=>{
                const {fields,actions,...grant}=policy.byKind.get(keys[i]);
                const {id,x,y,w,h}=c;
                const bounds=[x,y,w,h].every(Number.isFinite)?{x,y,w,h}:undefined;
                const result={...grant,id,bounds,label:c.accessibleName||c.label||id,role:c.role??c.kind,
                    actions:actions.map(({op,input})=>({op,input,ticket:{session,revision,id,op}}))};
                for(const key of fields) if(c[key]!==undefined) result[key]=c[key];
                if(c.parts && !result.sensitive) result.parts=c.parts;
                return result;
            });
            view={...model,session,revision,controls};
        }
        return structuredClone(view);
    }
    function invoke(ticket,value,time=performance.now(),prefs={}) {
        const {session:caller,revision:rev,id,op}=ticket??{};
        if(typeof caller!=='string'||!Number.isSafeInteger(rev)||caller.includes('\0')) return {ok:false,status:409};
        if([id,op].some(s=>typeof s!=='string'||s.includes('\0'))) return {ok:false,status:403};
        const matches=resolve().controls.filter(c=>c.id===id);
        const source=matches.length?facts(matches[0],matches.length):'';
        const domain=matches[0]?.inputType;
        const literal=op==='input' && (domain==='bool'||domain==='nat');
        const input=value==null?'none':typeof value!=='string'||value.includes('\0')?'invalid':
            literal?(value.length<=16?'='+value:'invalid'):value===''?'empty':'str';
        const status=ask(source,caller,String(rev),id,op,input);
        return status===200?{ok:true,reply:perform(id,op,value??'',time,prefs)}:{ok:false,status};
    }
    return {describe,invoke,get revision(){return revision;},advance(){revision++;view=undefined;}};
}

// One resident program per stage. A shape exchange and all its intermediate
// tokens are private to the update. Commit once, or keep the previous frame.
export function createStage(program,observer) {
    const query=program.query??((...args)=>JSON.parse(program.call(...args)));
    const frame=program.frame??query;
    let width=1,height=1,state,plates=[],dirty=true,closed=false,typography,manifest,services;
    let preferences={};
    function invoke(op,time,{x=0,y=0,key='',device='',pointer='',pressure=0,buttons=0,...f}={},
                    token=state?.token??'',w=width,h=height) {
        if(closed) throw Error('Stage is closed');
        const flags=[f.reduced,f.full,f.shift,f.ctrl,f.alt,f.meta,f.secondary,f.other]
            .map(b=>b?'1':'0').join('');
        const attrs=[flags,device,pointer,Math.round(1000*Math.min(1,Math.max(0,pressure||0))),buttons];
        const px=n=>Math.max(0,Math.round(n||0));
        if(f.target!=null || f.scale!=null || f.keyboardHeight || f.safeTop || f.safeBottom || f.safeLeft || f.safeRight)
            attrs.push(px(f.safeTop),px(f.safeRight),px(f.safeBottom),px(f.safeLeft),
                px((f.scale??1)*1000),px(f.keyboardHeight),f.target??'');
        return frame(token,op,String(px(x)),String(px(y)),key,
            String(Math.max(1,Math.ceil(time))),String(w),String(h),attrs.join('|'));
    }
    try {
        manifest=invoke('manifest',0);
        if(manifest.engine!==1) throw Error('Unsupported Foil stage version '+manifest.engine);
    } catch(error) {
        program.close();
        throw error;
    }
    // The host advertises installed services. The published Foil stage chooses them.
    function provision(available=[]) {
        if(!manifest.provision) return;
        if(state || services || closed) throw Error('Cannot change providers on a mounted stage');
        const providers=[...new Set(available)];
        if(typography?.address && !providers.includes(typography.address)) providers.push(typography.address);
        if(providers.some(s=>typeof s!=='string'||!s.startsWith('/')||/[|\0]/.test(s)))
            throw Error('Invalid provider address');
        const plan=invoke('providers',0,{key:providers.join('|')});
        if(!plan.ready) throw Error('Missing required providers: '+plan.missing.join(', '));
        services={providers,capabilities:[{...plan,binding:program.entry,contract:'mount',status:'active'}]};
        return structuredClone(plan);
    }
    // A missing list preserves the raw stream. Check at the driver boundary
    // after native text and clipboard handling, before applying any effects.
    const down=manifest.keyDown && new Set(manifest.keyDown);
    const up=manifest.keyUp && new Set(manifest.keyUp);
    function accepts({op,key}) {
        const keys=op==='key'?down:op==='keyup'?up:null;
        return !keys || keys.has(key);
    }
    const reflection=createReflection(query,
        ()=>closed||!state?null:{
            pin:program.pin,entry:program.entry,title:manifest.title,protocol:manifest.protocol,
            width,height,focus:state.focus,controls:state.controls,...services
        },
        (id,op,value,time,prefs)=>dispatch({...prefs,op,target:id,
            key:op==='activate'||op==='focus'?id:value,device:'action'},time)
    );
    function update(event,time,resizing=false,w=width,h=height) {
        observer?.begin?.(event.op);
        const call=(op,e,token)=>invoke(op,time,e,token,w,h);
        const layout=resizing && !manifest.inlinePlates ? call('layout',event) : plates;
        let next=call(event.op,event);
        for(let i=0;next.shape!=null;i++){
            if(!typography) throw Error('Missing typography provider');
            if(i>=8) throw Error('Too many shape requests');
            if(typeof next.token!=='string') throw Error('Missing shape continuation');
            const key=typography.measure(next.shape);
            const {shape,...partial}=next;
            next={...partial,...call('shaped',{...event,key},next.token)};
        }
        if(typeof next.token!=='string') throw Error('Missing Foil session token');
        if(layout!==plates && (!Array.isArray(layout) || !layout.every(Array.isArray))) throw Error('Invalid stage layout');
        if((next.items!=null && !Array.isArray(next.items)) || (next.controls!=null && !Array.isArray(next.controls)))
            throw Error('Invalid stage projection');
        if(next.plates!=null) {
            if(typeof next.plates!=='object' || Array.isArray(next.plates)) throw Error('Invalid plate update');
            for(const [index,items] of Object.entries(next.plates)) {
                if(!/^(0|[1-9]\d*)$/.test(index) || Number(index)>=0xffffffff || !Array.isArray(items))
                    throw Error('Invalid plate update');
            }
            Object.assign(layout,next.plates);
        }
        width=w;
        height=h;
        plates=layout;
        if(resizing || next.items || next.plates || next.runs || next.still!==state?.still) dirty=true;
        if(resizing || next.token!==state?.token || next.controls || next.focus!==state?.focus)
            reflection.advance();
        state={...next,runs:next.runs??state?.runs,items:next.items??state?.items??[],controls:next.controls??state?.controls??[]};
        observer?.reply?.(event.op,next,state,plates);
        return next;
    }
    function dispatch(event,time) {
        if(!state) throw Error('Resize the stage before input');
        return update({...preferences,...event},time);
    }
    return {
        manifest,provision,dispatch,accepts,entry:program.entry,query,describe:reflection.describe,
        invoke:(...args)=>closed?{ok:false,status:409}:reflection.invoke(...args),
        inspectPin:program.inspectPin,
        get revision(){return reflection.revision;},
        get state(){return state;},
        setTypography(provider){
            if(services) throw Error('Cannot change providers on a mounted stage');
            typography=provider;
            provider.setBreaker?.(key=>invoke('breaks',0,{key}));
        },
        resize(w,h,time,prefs={}) {
            if(manifest.provision && !services) provision();
            const next=update({...prefs,op:state?'resize':'init'},time,true,Math.max(1,Math.round(w)),Math.max(1,Math.round(h)));
            const {safeTop,safeRight,safeBottom,safeLeft,keyboardHeight,scale,reduced,full}=prefs;
            preferences={safeTop,safeRight,safeBottom,safeLeft,keyboardHeight,scale,reduced,full};
            return next;
        },
        get dirty(){return dirty;},
        present(renderer,time) {
            if(closed || !state) throw Error('Stage is inactive');
            observer?.submit?.(dirty);
            renderer.submit(state,plates,dirty,time);
            dirty=false;
            observer?.submitted?.();
        },
        invalidate(){dirty=true;},
        close(){
            if(!closed) {
                reflection.advance();
                program.close();
            }
            closed=true;
        }
    };
}

// Drivers share the exact texture bindings, fixed-point units and clock.
export function submission(state,textures,width,height,time) {
    const uniforms={};
    for(const [name,value] of Object.entries(state.uniforms??{})) {
        uniforms[name]=Array.isArray(value)?value.map(n=>n/1000):[value/1000];
    }
    uniforms.time=[state.animate?time/1000:0];
    uniforms.size=[width,height];
    const samplers=state.samplers??[];
    for(const {focus,texture} of samplers) {
        const t=textures[texture];
        if(!t) throw Error('Unknown texture '+texture);
        if(focus) uniforms[focus]=[(t.x??50)/100,(t.y??50)/100];
    }
    return {uniforms,samplers};
}

// A single full-screen triangle has no vertex buffer and no internal seam.
export const vertex = `#version 300 es
out vec2 uv;
void main(){
    vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
    uv=vec2(p.x,1.-p.y);
    gl_Position=vec4(p*2.-1.,0.,1.);
}`;

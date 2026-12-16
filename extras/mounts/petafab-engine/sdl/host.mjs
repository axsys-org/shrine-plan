import {pathToFileURL} from 'node:url';
import {createRequire} from 'node:module';
import {readFile} from 'node:fs/promises';
import {join,resolve} from 'node:path';
import {createStage,submission,vertex} from '../core.mjs';
import {vectorLayer} from '../vector.mjs';

const require=createRequire(import.meta.url);
export async function openWindow({program,assets,driver,width=1280,height=800,hidden=false,reduced=false,onEffect,observer}) {
    const {createCanvas,Path2D,loadImage}=require('@napi-rs/canvas');
    const native=require(resolve(driver));
    const device=(packet,pixels)=>JSON.parse(pixels?native(JSON.stringify(packet),pixels):native(JSON.stringify(packet)));
    const stage=createStage(program,observer);
    const {title,textures=[],fragment='',paths,coalesceMoves}=stage.manifest;
    let type,size,canvas,ctx,draw,cursor,closed=false,captured=false,shader=false,fallback;
    let text=false,area,composing=false,suspended=false;
    const stats={frames:0,uploads:0};
    const prefs=()=>({
        full:size.full,reduced,scale:size.pw/size.w,
        safeTop:size.safeTop,safeBottom:size.safeBottom,safeLeft:size.safeLeft,safeRight:size.safeRight
    });
    function close(){
        if(closed) return;
        closed=true;
        if(size) device({op:'close'});
        type?.close();
        stage.close();
    }
    function apply(reply,event) {
        const requested=reply.cursor??'default';
        if(requested!==cursor) {
            cursor=requested;
            device({op:'cursor',value:cursor});
        }
        // Touch contacts are tracked by SDL, capture is for the system mouse.
        if((reply.capture && event.device==='mouse') ||
            (captured && (event.op==='cancel' || (event.op==='up' && event.device==='mouse')))) {
            captured=!!reply.capture;
            device({op:'capture',value:captured});
        }
        if(reply.textInput!=null) {
            text=reply.textInput;
            const region=text && {
                x:Math.round(text.x??0), y:Math.round(text.y??0),
                w:Math.max(1,Math.round(text.w??1)), h:Math.max(1,Math.round(text.h??1))
            };
            if(region && (!area || Object.keys(region).some(k=>region[k]!==area[k])))
                device({op:'text',value:true,...region});
            else if(!region && area) {
                device({op:'text',value:false});
                composing=false;
            }
            area=region;
        }
        if(['fullscreen','exitFullscreen'].includes(reply.effect))
            device({op:'fullscreen',value:reply.effect==='fullscreen'});
        else if(reply.effect) onEffect?.(reply.effect);
        return reply;
    }
    function dispatch(event,time) {
        return apply(stage.dispatch({...prefs(),...event},time),event);
    }
    function send(event,time=performance.now()){
        if(event.op==='suspend') {
            suspended=true;
            event={op:'cancel'};
        }
        if(event.op==='resume') {
            suspended=false;
            stage.invalidate();
        }
        if(event.op==='resize') {
            if(!event.pw || !event.ph || !event.w || !event.h) return;
            if(canvas && ['pw','ph','w','h','safeLeft','safeTop','safeRight','safeBottom','full']
                .every(k=>size[k]===event[k])) return;
            size=event;
            if(!canvas || canvas.width!==size.pw || canvas.height!==size.ph) {
                canvas=createCanvas(size.pw,size.ph);
                ctx=canvas.getContext('2d');
            }
            ctx.setTransform(size.pw/size.w,0,0,size.ph/size.h,0,0);
            return apply(stage.resize(size.w,size.h,time,prefs()),event);
        }
        if(event.op==='cancel' && composing) {
            composing=false;
            device({op:'clearComposition'});
        }
        if(event.op==='compositionupdate') {
            if(!text) return;
            if(!composing && event.key) {
                composing=true;
                dispatch({op:'compositionstart',device:'keyboard'},time);
            }
            if(!event.key) {
                if(!composing) return;
                composing=false;
                event={op:'compositionend',device:'keyboard'};
            }
        }
        if(event.op==='beforeinput') {
            if(!text) return;
            if(composing) {
                composing=false;
                dispatch({op:'compositionend',device:'keyboard'},time);
            }
        }
        if(text && (event.op==='key' || event.op==='keyup')) {
            if(composing) return;
            const command=event.ctrl || event.meta;
            if(!command && Array.from(event.key).length===1) return;
            if(command && ['c','v','x'].includes(event.key.toLowerCase())) {
                if(event.op==='keyup') return;
                const shortcut=event.key.toLowerCase();
                if(shortcut==='v') {
                    const value=device({op:'paste'});
                    if(value) return dispatch({op:'beforeinput',key:value.replace(/\r\n?/g,'\n'),device:'keyboard'},time);
                    return;
                }
                const {value,anchor,caret}=text;
                if(typeof value==='string' && Number.isInteger(anchor) && Number.isInteger(caret) && anchor!==caret) {
                    const selected=Buffer.from(value).subarray(Math.min(anchor,caret),Math.max(anchor,caret));
                    device({op:'copy',value:selected.toString()});
                    if(shortcut==='x') return dispatch({op:'key',key:'Delete',device:'keyboard'},time);
                }
                return;
            }
        }
        if(stage.accepts(event)) return dispatch(event,time);
    }
    function invoke(ticket,value) {
        const result=stage.invoke(ticket,value,performance.now(),prefs());
        if(result.ok) apply(result.reply,{op:'activate'});
        return result;
    }
    const renderer={
        submit(state,plates,dirty,time) {
            if(dirty) {
                draw(ctx,state,plates,size.w,size.h,!shader);
                stats.uploads++;
            }
            const packet=shader && submission(state,textures,size.pw,size.ph,time);
            device({op:'draw',...packet},dirty?canvas.data():undefined);
            stats.frames++;
        }
    };
    function frame(time=performance.now(),capture=false) {
        if(suspended) return;
        if(stage.state.tick) send({op:'clock'},time);
        stage.present(renderer,time);
        let image;
        if(capture) {
            const pixels=Buffer.alloc(size.pw*size.ph*4);
            device({op:'read'},pixels);
            image=createCanvas(size.pw,size.ph);
            const target=image.getContext('2d');
            const data=target.createImageData(size.pw,size.ph),row=size.pw*4;
            if(shader) {
                for(let i=0;i<size.ph;i++) data.data.set(pixels.subarray(i*row,(i+1)*row),(size.ph-i-1)*row);
            } else data.data.set(pixels);
            target.putImageData(data,0,0);
        }
        device({op:'swap'});
        return image;
    }
    function pump(wait=true) {
        const animated=()=>stage.state.tick || (shader && stage.state.animate);
        const waiting=suspended || !animated();
        let pending,changed=false;
        const deliver=event=>{
            send(event);
            changed=true;
        };
        // Bound input work between swaps. Only applications requesting latest
        // positions opt in. Preserve button changes and pointer boundaries.
        for(let i=0;i<64;i++) {
            const event=device({op:'poll',wait:wait && i===0 && waiting});
            if(!event) break;
            const moving=coalesceMoves && event.op==='move';
            if(pending && (!moving || pending.device!==event.device ||
                pending.pointer!==event.pointer || pending.buttons!==event.buttons)) {
                deliver(pending);
                pending=undefined;
            }
            if(event.op==='quit') return false;
            if(moving) pending=event;
            else deliver(event);
        }
        if(pending) deliver(pending);
        if(!suspended && (stage.dirty || animated() || (shader && changed))) frame();
        else observer?.idle?.();
        return true;
    }
    try {
        const request={op:'open',title,w:width,h:height,hidden,fragment:''};
        if(fragment) {
            try {
                size=device({...request,vertex,fragment,count:textures.length});
                shader=true;
            } catch(error) {
                if(!textures.length) throw error;
                fallback=error.message;
            }
        }
        size??=device(request);
        const shapes=paths?JSON.parse(await readFile(join(assets,paths),'utf8')):[];
        const images=await Promise.all(textures.map(t=>loadImage(join(assets,t.file))));
        if(shader) for(const [index,image] of images.entries()) {
            const {width:w,height:h}=image;
            const tmp=createCanvas(w,h);
            const c=tmp.getContext('2d');
            c.drawImage(image,0,0);
            device({op:'texture',index,w,h},Buffer.from(c.getImageData(0,0,w,h).data.buffer));
        }
        if(stage.manifest.typography) {
            const {openTypography}=await import(pathToFileURL(join(assets,'../engine/typography.mjs')));
            type=await openTypography(assets);
            stage.setTypography(type);
        }
        draw=vectorLayer({Path2D,shapes,images,textures,type});
        send(size);
        return {stage,stats,renderer:size.renderer,backend:size.backend,fallback,send,frame,pump,close,invoke,describe:stage.describe,inspectPin:stage.inspectPin,
            get revision(){return stage.revision;},get suspended(){return suspended;},
            poll:(wait=false)=>device({op:'poll',wait})};
    } catch(error) {
        close();
        throw error;
    }
}

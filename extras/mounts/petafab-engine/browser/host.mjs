import {createStage,submission} from '../core.mjs';
import {vectorLayer} from '../vector.mjs';
import {audioSink} from './audio.mjs';
import {connect} from './devices.mjs';
import {accessibilityBridge} from './accessibility.mjs';

// One fullscreen stage. Ownership of the PLAN program transfers to the host.
export async function mount({program,canvas,back,mirror,assets,observer}) {
    const stage=createStage(program,observer);
    const {manifest}=stage;
    const lifecycle=new AbortController();
    const {signal}=lifecycle;
    const listen=(target,name,fn)=>target.addEventListener(name,fn,{signal});
    const reduced=matchMedia('(prefers-reduced-motion: reduce)');
    let metrics;
    const visual=window.visualViewport;
    const origin={left:0,top:0};
    const prefs=()=>({...metrics,reduced:reduced.matches,full:!!document.fullscreenElement});
    const audio=manifest.frequencies && audioSink(manifest.frequencies);
    let type,gpu,raf=0,disposed=false,fallback;
    function close(){
        if(disposed) return;
        disposed=true;
        lifecycle.abort();
        cancelAnimationFrame(raf);
        gpu?.close();
        type?.close();
        audio?.close();
        stage.close();
        mirror.replaceChildren();
        document.body.removeAttribute('aria-activedescendant');
    }
    try {
        document.title=manifest.title;
        document.body.setAttribute('aria-label',manifest.title);
        const textures=manifest.textures??[];
        const images=await Promise.all(textures.map(async ({file})=>{
            const img=new Image();
            img.src=new URL(file,assets);
            await img.decode();
            return img;
        }));
        const shapes=manifest.paths?await (await fetch(new URL(manifest.paths,assets))).json():[];
        if(manifest.typography) {
            const {openTypography}=await import('../typography.mjs');
            type=await openTypography(assets,manifest.fontSet);
            stage.setTypography(type);
        }
        const draw=vectorLayer({Path2D,shapes,images,textures,type});
        const ctx=canvas.getContext('2d');
        if(!ctx) throw Error('Petafab requires a Canvas 2D vector surface');
        const available=['/io/render/canvas','/io/cursor/system'];
        if(window.PointerEvent) available.push('/io/input/pointer/single','/io/input/pointer/multi');
        if(manifest.paths) available.push('/io/text/outlines/bundle');
        stage.provision(available);
        // Ordinary vector stages skip even the GPU module fetch.
        let passes;
        if(manifest.wgsl || manifest.fragment) {
            try {passes=await import('./gpu.mjs');}
            catch(error) {fallback=error.message;}
        }
        // A canvas is locked to its first context type. Negotiate WebGPU on
        // a spare canvas before replacing the original WebGL fallback target.
        const original=back;
        if(passes && manifest.wgsl) {
            const candidate=back.cloneNode(false);
            try {
                gpu=await passes.createWebGPU(candidate,manifest.wgsl,images,useFallback);
                back.replaceWith(candidate);
                back=candidate;
            } catch(error) { fallback=error.message; }
        }
        const mirrorState=accessibilityBridge(mirror,send,signal);
        const devices=connect(canvas,send,signal,()=>origin);
        let width=0,height=0,scale=0,surfaceDirty=true;
        const renderer={
            submit(state,plates,dirty,time) {
                // Changing either backing dimension clears the canvas. Keep the old
                // pixels until the new display list is ready, then resize and paint together.
                if(surfaceDirty) {
                    const w=Math.max(1,Math.round(width*scale));
                    const h=Math.max(1,Math.round(height*scale));
                    // A framebuffer allocation per pointer step costs more than drawing.
                    // Keep a bounded margin. The fullscreen viewport clips unused pixels.
                    const fit=(size,needed)=>size>=needed && size-needed<512
                        ?size:Math.ceil(needed/128)*128;
                    const cw=fit(canvas.width,w),ch=fit(canvas.height,h);
                    if(canvas.width!==cw) canvas.width=cw;
                    if(canvas.height!==ch) canvas.height=ch;
                    canvas.style.width=cw/scale+'px';
                    canvas.style.height=ch/scale+'px';
                    ctx.setTransform(scale,0,0,scale,0,0);
                    gpu?.resize(width,height,scale);
                    surfaceDirty=false;
                }
                if(gpu) {
                    try {gpu.paint(submission(state,textures,back.width,back.height,time));}
                    catch(error) {
                        if(gpu.backend!=='webgpu') throw error;
                        useFallback(error.message);
                        dirty=true;
                    }
                }
                if(dirty) draw(ctx,state,plates,width,height,!gpu,canvas.width/scale,canvas.height/scale);
            }
        };
        function schedule(){
            if(!raf && !suspended && !document.hidden && !disposed) raf=requestAnimationFrame(frame);
        }
        function frame(time) {
            raf=0;
            if(stage.state.tick) apply(stage.dispatch({op:'clock',...prefs()},performance.now()),'clock');
            stage.present(renderer,time);
            if(stage.state.tick || (gpu && stage.state.animate)) schedule();
        }
        function apply(reply,op){
            canvas.style.cursor=reply.cursor??'default';
            devices.update(reply,mirrorState(reply),op);
            audio?.update(reply);
            if(reply.effect==='fullscreen') document.documentElement.requestFullscreen();
            else if(reply.effect==='exitFullscreen') document.exitFullscreen();
            else if(reply.effect?.startsWith('https://')) window.open(reply.effect,'_blank','noopener,noreferrer');
        }
        function send(event) {
            if(!stage.accepts(event)) return {};
            const reply=stage.dispatch({...event,...prefs()},performance.now());
            apply(reply,event.op);
            if(stage.dirty || gpu || stage.state.tick) schedule();
            else if(!raf) observer?.idle?.();
            return reply;
        }
        function resize(immediate=false) {
            // Pinch zoom magnifies the layout. It must not shrink the stage.
            // With a software keyboard at 1x, keep the caret in the visible area.
            const useVisible=visual && visual.scale===1;
            const keyboardHeight=useVisible?Math.max(0,innerHeight-Math.round(visual.height)):0;
            const w=Math.max(1,innerWidth),h=Math.max(1,innerHeight-keyboardHeight);
            const left=useVisible?Math.round(visual.offsetLeft):0;
            const top=useVisible?Math.round(visual.offsetTop):0;
            const css=getComputedStyle(mirror);
            const next={
                scale:devicePixelRatio,keyboardHeight,
                safeTop:Math.max(0,Math.round(parseFloat(css.paddingTop))-top),
                safeLeft:Math.max(0,Math.round(parseFloat(css.paddingLeft))-left),
                safeBottom:Math.max(0,Math.round(parseFloat(css.paddingBottom))-keyboardHeight+top),
                safeRight:Math.round(parseFloat(css.paddingRight))
            };
            const changed=width!==w || height!==h || origin.left!==left || origin.top!==top ||
                Object.keys(next).some(k=>next[k]!==metrics[k]);
            if(changed) {
                origin.left=left;
                origin.top=top;
                metrics=next;
                const shift=left || top?'translate('+left+'px,'+top+'px)':'';
                canvas.style.transform=back.style.transform=shift;
                back.style.height=keyboardHeight?h+'px':'';
                apply(stage.resize(w,h,performance.now(),prefs()),width?'resize':'init');
                width=w;
                height=h;
            } else if(!surfaceDirty) return;
            scale=next.scale;
            surfaceDirty=true;
            stage.invalidate();
            if(immediate && !document.hidden) {
                cancelAnimationFrame(raf);
                frame(performance.now());
            } else schedule();
        }
        function restore() {
            if(passes && manifest.fragment) {
                try { gpu=passes.createPass(back,manifest.fragment,images); }
                catch(err) { fallback=err.message; }
            }
            surfaceDirty=true;
            resize();
        }
        function useFallback(reason) {
            if(disposed || gpu?.backend!=='webgpu') return;
            fallback=reason;
            gpu.close();
            gpu=null;
            viewport.unobserve(back);
            original.style.cssText=back.style.cssText;
            back.replaceWith(original);
            back=original;
            viewport.observe(back);
            restore();
        }
        listen(canvas,'contextrestored',()=>{
            surfaceDirty=true;
            resize();
        });
        listen(original,'webglcontextlost',e=>{
            e.preventDefault();
            fallback='WebGL context lost';
            gpu=null;
            stage.invalidate();
            schedule();
        });
        listen(original,'webglcontextrestored',restore);
        // An embedded viewport can change during layout, after the resize
        // event phase. Paint in this frame instead of waiting for another one.
        // The background canvas always tracks the exact CSS viewport.
        const viewport=new ResizeObserver(()=>resize(true));
        viewport.observe(back);
        signal.addEventListener('abort',()=>viewport.disconnect(),{once:true});
        listen(window,'resize',()=>resize());
        if(visual) {
            listen(visual,'resize',()=>resize());
            listen(visual,'scroll',()=>resize());
        }
        // A display migration can change the pixel ratio with no logical resize.
        function watchScale() {
            const media=matchMedia('(resolution: '+devicePixelRatio+'dppx)');
            media.addEventListener('change',()=>{resize();watchScale();},{once:true,signal});
        }
        watchScale();
        listen(document,'fullscreenchange',()=>send({op:'prefs'}));
        listen(reduced,'change',()=>send({op:'prefs'}));
        let suspended=false;
        function visibility(hidden) {
            if(suspended===hidden) return;
            suspended=hidden;
            audio?.visibility(hidden);
            if(hidden) {
                devices.cancel();
                cancelAnimationFrame(raf);
                raf=0;
            } else {
                resize();
                stage.invalidate();
                send({op:'resume'});
            }
        }
        listen(document,'visibilitychange',()=>visibility(document.hidden));
        listen(window,'pagehide',e=>{if(e.persisted) visibility(true);else close();});
        listen(window,'pageshow',e=>{if(e.persisted) visibility(false);});
        if(gpu) resize();
        else restore();
        function invoke(ticket,value) {
            const result=stage.invoke(ticket,value,performance.now(),prefs());
            if(result.ok) {
                apply(result.reply,'activate');
                schedule();
            }
            return result;
        }
        return {close,send,describe:stage.describe,inspectPin:stage.inspectPin,invoke,
            get backend(){return gpu?.backend??'canvas2d';},get fallback(){return fallback;},
            get revision(){return stage.revision;}};
    } catch(error) {
        close();
        throw error;
    }
}

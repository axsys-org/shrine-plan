import {scrollLayer} from './wasm/scroll-scene.mjs';
import {flags as F} from './wasm/text-api.mjs';
import {PAGE, openText, Images, slug} from './atlas.js';

export function sliderInset(k,n) {
    return k.thumbInset(n.w,n.h,k.bindings.inset.includes(n.style));
}
async function shader(device,name) {
    const res=await fetch('./'+name+'.wgsl');
    if (!res.ok) throw Error('Missing '+name+' shader: '+res.status);
    const code=await res.text();
    // A rejected edit must not reach the device-loss handler.
    device.pushErrorScope('validation');
    let module, result;
    try { module=device.createShaderModule({label:'Goobase '+name,code}); }
    finally { result=await device.popErrorScope(); }
    if(result) throw Error(result.message);
    const errors=(await module.getCompilationInfo()).messages.filter(m=>m.type==='error');
    if (errors.length) throw Error(errors.map(e=>name+':'+e.lineNum+' '+e.message).join('\n'));
    return module;
}

// Browser-owned handles stay here. WASM owns the commands, clipping,
// transient marks, hit bands, glyph spans and the packed shader buffer.
const rgb=(v,missing=-1)=>v==='none'||v==='transparent'?-1:typeof v==='number'?v:v?parseInt(v.slice(1),16):missing;
const motion=matchMedia('(prefers-reduced-motion: reduce)');
function displayList(atlas) {
    const {api}=atlas, epochs=new Map(), inputs=[], assets=[], resources=[null];
    let refs, page, width, height, stream;
    const id=key=>refs.get(key)??-1;
    function index(scene,indices,{order,patches},w,h) {
        if (page!==scene.page) {epochs.clear();atlas.clear();page=scene.page;}
        refs=indices; width=w; height=h;
        inputs.length=assets.length=0;
        const bytes=scene.display;
        const ptr=api.beginList(w,h,scene.items.length,bytes.length);
        // beginList preserves the prefix when only row order or offsets change.
        if (stream!==bytes) {
            new Uint8Array(api.memory.buffer,ptr,bytes.length).set(bytes);
            stream=bytes;
        }
        new Uint32Array(api.memory.buffer,ptr+bytes.length,order.length).set(order);
        for(const at of patches) {
            const i=scene.items[at], c=i.clip;
            api.shift(at,i.focusFor?id(i.focusFor):at,
                i.x,i.y,i.w,i.h,c?.x??0,c?.y??0,c?.w??w,c?.h??h);
        }
        const n=api.mount();
        if(n<0) throw Error('Invalid Foil display stream');
        // Field allocation can grow memory. Borrow no views across it.
        const links=new Int32Array(api.memory.buffer,api.links(),n).slice();
        for(let j=0;j<n;j+=3) {
            const i=scene.items[links[j]], slot=links[j+1], flags=links[j+2];
            const field=flags&F.Editable, range=flags&F.Range;
            if(i.shimmer?.once && !epochs.has(i.id)) epochs.set(i.id,performance.now());
            if(field || i.shimmer?.once) api.attach(slot,field?atlas.field(i.id):0,epochs.get(i.id)||0);
            if(field || range || flags&F.Choice) inputs.push({i,slot,field,range});
            if(flags&(F.Image|F.Asset)) assets.push({i,slot});
        }
    }
    function frame(state,patches,density,pw,ph,images) {
        api.viewport(pw/width,ph/height);
        api.highlight(-1,0,0,0,0,0);
        for(const [before,r] of patches||[]) api.highlight(before,r?.x,r?.y,r?.w,r?.h,rgb(r?.fill));
        for(const {slot,i,field,range} of inputs) {
            const v=(i.id===state.focus?state.preedit:undefined)??state.drafts.get(i.id)??i.value??'';
            if(field) api.draft(slot,atlas.store(String(v)));
            else api.control(slot,i.maximum||0,range?v===''?-1:Number(v):v==='mixed'?2:+(v==='true'));
        }
        resources.length=1;
        for(const {slot,i} of assets) {
            const mesh=i.style==='model' && images.mesh(i.value);
            const image=mesh||(i.kind==='image' && images.get(i.value)), map=images.material(i.surfaceMap);
            const ref=image?(resources.push(image)-1)*(mesh?-1:1):0;
            api.asset(slot,ref,map?resources.push(map)-1:i.surfaceMap==='prism'?-1:0);
        }
        const args=[density,performance.now(),id(state.focus),id(state.hover),id(state.pressed),state.keyboard,
            state.caret,state.anchor,state.caretUpstream,motion.matches,slug];
        let count=api.render(...args);
        if(count<0) {atlas.reset();count=api.render(...args);}
        if(count<0) throw Error('Visible glyphs exceed atlas capacity');
        const runs=[], packed=new Float32Array(api.memory.buffer,api.passes(),19*api.passCount());
        for(let p=0;p<packed.length;p+=19) {
            const clip={x:packed[p],y:packed[p+1],w:packed[p+2],h:packed[p+3]}, key=packed[p+6];
            runs.push(key< -1?{clip,mesh:resources[-key-1],root:packed.subarray(p+7,p+19)}:
                {clip,first:packed[p+7],last:packed[p+8],start:packed[p+4],count:packed[p+5],image:resources[key],snapshot:key===-1});
        }
        return {count,runs,dy:0,memory:new Uint8Array(api.memory.buffer,api.batch(),count*80),animated:api.animated()};
    }
    function stats() {
        const [builds,labels,reused,visible]=[0,1,2,3].map(api.displayStats);
        return {builds,labels,reused,visible};
    }
    // Editable glyphs use the intersection of the field and its clip.
    // Remount a field crossing the viewport edge instead of moving that cut.
    function clipped(view,dy) {
        return inputs.some(({field,i})=>field && i.clip===view &&
            (i.y+Math.min(0,dy)<view.y || i.y+i.h+Math.max(0,dy)>view.y+view.h));
    }
    return {index,frame,pick:api.pick,stats,clipped,editing:id=>id && inputs.some(({field,i})=>field && i.id===id)};
}

async function webgpuDevice(canvas,retry) {
    if (!navigator.gpu) throw Error('WebGPU is unavailable here. Open this local URL in a WebGPU-enabled browser.');
    let adapter;
    // The browser GPU process can report no adapter while its first device starts.
    for (const delay of retry?[0,300,900]:[0]) {
        if(delay) await new Promise(resolve=>setTimeout(resolve,delay));
        adapter=await navigator.gpu.requestAdapter();
        if(adapter) break;
    }
    if (!adapter) throw Error('The browser could not acquire a WebGPU adapter.');
    const device=await adapter.requestDevice();
    try {
        return await configureWebGPU(canvas,device);
    } catch (error) {
        device.destroy();
        throw error;
    }
}

async function configureWebGPU(canvas,device) {
    const [vert,frag]=await Promise.all([shader(device,'vertex'),shader(device,'fragment')]);
    const context=canvas.getContext('webgpu'),format=navigator.gpu.getPreferredCanvasFormat();
    context.configure({device,format,alphaMode:'premultiplied',usage:GPUTextureUsage.RENDER_ATTACHMENT|GPUTextureUsage.COPY_SRC});
    const over={operation:'add',srcFactor:'one',dstFactor:'one-minus-src-alpha'};
    const preview=new URLSearchParams(location.search).has('live-shaders') &&
        ['127.0.0.1','localhost'].includes(location.hostname);
    // An explicit layout lets the new pipeline reuse all resident bind groups.
    const layout=preview?device.createPipelineLayout({bindGroupLayouts:[device.createBindGroupLayout({
        entries:[{buffer:{type:'uniform'}},{buffer:{type:'read-only-storage'}},
            {texture:{viewDimension:'2d-array'}},{sampler:{}},{texture:{}},{sampler:{}},
            {texture:{sampleType:'uint'}}].map((entry,binding)=>({...entry,binding,
                visibility:GPUShaderStage.FRAGMENT|(binding<2?GPUShaderStage.VERTEX:0)}))
    })]}):'auto';
    const build=fragment=>device.createRenderPipelineAsync({label:'Goobase atlas',layout,
        vertex:{module:vert,entryPoint:'vertexMain'},fragment:{module:fragment,entryPoint:'fragmentMain',
            targets:[{format,blend:{color:over,alpha:over}}]}});
    let pipeline=await build(frag), stream, revision=0;
    function listen(redraw) {
        if(!preview) return;
        stream=new EventSource('/_shaders');
        stream.onmessage=async event=>{
            if(JSON.parse(event.data)!=='paints.frag.wgsl') return;
            const ticket=++revision;
            try {
                const next=await build(await shader(device,'paints.frag'));
                if(ticket!==revision) return;
                pipeline=next;
                delete canvas.dataset.shaderError;
                canvas.dataset.shaderRevision=String(ticket);
                redraw();
            } catch(error) {
                if(ticket===revision) canvas.dataset.shaderError=error.message;
            }
        };
    }
    device.addEventListener('uncapturederror',event=>{
        canvas.dispatchEvent(new CustomEvent('goobase-device-lost',{detail:event.error}));
    });
    const viewport=new Float32Array(4);
    const uniforms=[0,1].map(()=>device.createBuffer({size:16,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}));
    const sampler=device.createSampler({minFilter:'linear',magFilter:'linear'});
    let storage=null, storageSize=0, bindingAtlas=null;
    let modelPipeline, depth, backdrop;
    const poses=[];
    async function createMesh(vertices,indices) {
        if(!modelPipeline) {
            const [vs,fs]=await Promise.all([shader(device,'model-vertex'),shader(device,'model-fragment')]);
            modelPipeline=await device.createRenderPipelineAsync({label:'Goo mesh',layout:'auto',
                vertex:{module:vs,entryPoint:'vertexMain',buffers:[0,1].map(shaderLocation=>({
                    arrayStride:16,attributes:[{shaderLocation,offset:0,format:'float32x4'}]}))},
                depthStencil:{format:'depth24plus',depthWriteEnabled:true,depthCompare:'less'},
                fragment:{module:fs,entryPoint:'fragmentMain',targets:[{format}]}});
        }
        const upload=(src,usage)=>{
            const dest=device.createBuffer({size:src.byteLength,usage:usage|GPUBufferUsage.COPY_DST});
            device.queue.writeBuffer(dest,0,src);
            return dest;
        };
        return {vertices:upload(vertices,GPUBufferUsage.VERTEX),normals:vertices.byteLength/2,
            indices:upload(indices,GPUBufferUsage.INDEX),count:indices.length};
    }
    const paths=device.createTexture({size:[1024,512],format:'rgba32uint',
        usage:GPUTextureUsage.TEXTURE_BINDING|GPUTextureUsage.COPY_DST});
    const pathView=paths.createView();
    const groups=new Map();
    function submit(frame,width,height,pw,ph,clear,atlas,blank) {
        const size=Math.max(80,frame.count*80);
        if(size>storageSize) {
            storageSize=Math.min(device.limits.maxStorageBufferBindingSize,2**Math.ceil(Math.log2(size)));
            if(size>storageSize) throw Error('Visible Goobase scene exceeds the storage-buffer limit');
            storage?.destroy();
            storage=device.createBuffer({label:'Goobase quads',size:storageSize,
                usage:GPUBufferUsage.STORAGE|GPUBufferUsage.COPY_DST});
            groups.clear();
        }
        if(bindingAtlas!==atlas.view) {bindingAtlas=atlas.view;groups.clear();}
        if(viewport[0]!==Math.fround(2/width) || viewport[1]!==Math.fround(2/height)) {
            viewport.set([2/width,2/height,0,0]);
            for(const buffer of uniforms) device.queue.writeBuffer(buffer,0,viewport);
        } else if(frame.dy) {
            viewport[3]=frame.dy;
            device.queue.writeBuffer(uniforms[1],12,viewport,3,1);
        }
        if(frame.memory && frame.count) device.queue.writeBuffer(storage,0,frame.memory,0,frame.count*80);
        const encoder=device.createCommandEncoder();
        const [r,g,b,a]=clear;
        const target=context.getCurrentTexture(),view=target.createView();
        if(backdrop && (backdrop.texture.width!==pw || backdrop.texture.height!==ph || !frame.runs.some(r=>r.snapshot))) {
            groups.delete(backdrop);
            backdrop.texture.destroy();
            backdrop=null;
        }
        const color={view,loadOp:'load',storeOp:'store'};
        let pass=encoder.beginRenderPass({colorAttachments:[{...color,clearValue:{r,g,b,a},loadOp:'clear'}]});
        let slot=0;
        pass.setPipeline(pipeline);
        for(const run of frame.runs) {
            const c=run.clip, fx=pw/width, fy=ph/height;
            const top=c.y+(run.local?frame.dy:0);
            const x=Math.max(0,Math.round(c.x*fx)),y=Math.max(0,Math.round(top*fy));
            const right=Math.min(pw,Math.round((c.x+c.w)*fx)),bottom=Math.min(ph,Math.round((top+c.h)*fy));
            if(right<=x||bottom<=y) continue;
            if(run.mesh) {
                pass.end();
                if(!depth || depth.width!==pw || depth.height!==ph) {
                    depth?.destroy();
                    depth=device.createTexture({size:[pw,ph],format:'depth24plus',usage:GPUTextureUsage.RENDER_ATTACHMENT});
                }
                if(!poses[slot]) {
                    const buffer=device.createBuffer({size:48,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST});
                    poses.push({buffer,group:device.createBindGroup({layout:modelPipeline.getBindGroupLayout(0),
                        entries:[{binding:0,resource:{buffer}}]})});
                }
                const {buffer,group}=poses[slot++],mesh=run.mesh;
                device.queue.writeBuffer(buffer,0,run.root);
                pass=encoder.beginRenderPass({colorAttachments:[color],depthStencilAttachment:{
                    view:depth.createView(),depthClearValue:1,depthLoadOp:'clear',depthStoreOp:'discard'}});
                pass.setScissorRect(x,y,right-x,bottom-y);
                pass.setPipeline(modelPipeline);
                pass.setBindGroup(0,group);
                pass.setVertexBuffer(0,mesh.vertices);
                pass.setVertexBuffer(1,mesh.vertices,mesh.normals);
                pass.setIndexBuffer(mesh.indices,'uint32');
                pass.drawIndexed(mesh.count);
                pass.end();
                pass=encoder.beginRenderPass({colorAttachments:[color]});
                pass.setPipeline(pipeline);
                continue;
            }
            if(run.snapshot) {
                pass.end();
                if(!backdrop) {
                    const texture=device.createTexture({size:[pw,ph],format,usage:GPUTextureUsage.TEXTURE_BINDING|GPUTextureUsage.COPY_DST});
                    backdrop={texture,view:texture.createView()};
                }
                encoder.copyTextureToTexture({texture:target},{texture:backdrop.texture},[pw,ph]);
                pass=encoder.beginRenderPass({colorAttachments:[color]});
                pass.setPipeline(pipeline);
            }
            const image=run.snapshot?backdrop:run.image||blank;
            if(!groups.has(image)) groups.set(image,[]);
            const pair=groups.get(image), lane=run.body && frame.dy?1:0;
            if(!pair[lane]) {
                const uniform=uniforms[lane];
                const resources=[{buffer:uniform},{buffer:storage},atlas.view,sampler,image.view,sampler,pathView];
                pair[lane]=device.createBindGroup({layout:pipeline.getBindGroupLayout(0),
                    entries:resources.map((resource,binding)=>({binding,resource}))});
            }
            pass.setScissorRect(x,y,right-x,bottom-y);
            pass.setBindGroup(0,pair[lane]);
            pass.draw(6,run.count,0,run.start);
        }
        pass.end();device.queue.submit([encoder.finish()]);
    }
    return {
        lost:device.lost,
        maxDimension:device.limits.maxTextureDimension2D,
        createMesh,
        createGlyphTexture(layers,old,oldLayers) {
            const texture=device.createTexture({label:'Goo glyph atlas',size:[PAGE,PAGE,layers],
                format:'r8unorm',usage:GPUTextureUsage.TEXTURE_BINDING|GPUTextureUsage.COPY_DST|GPUTextureUsage.COPY_SRC});
            if (old) {
                const encoder=device.createCommandEncoder();
                encoder.copyTextureToTexture({texture:old.texture},{texture},[PAGE,PAGE,oldLayers]);
                device.queue.submit([encoder.finish()]);
            }
            return {texture,view:texture.createView({dimension:'2d-array'})};
        },
        writePaths(x,y,w,h,data) {
            device.queue.writeTexture({texture:paths,origin:[x,y]},data,{bytesPerRow:16*w},[w,h]);
        },
        writeGlyph(atlas,x,y,layer,w,h,alpha) {
            device.queue.writeTexture({texture:atlas.texture,origin:[x,y,layer]},alpha,{bytesPerRow:w},[w,h,1]);
        },
        createImage(w,h,rgba) {
            const texture=device.createTexture({size:[w,h],format:'rgba8unorm',
                usage:GPUTextureUsage.TEXTURE_BINDING|GPUTextureUsage.COPY_DST});
            device.queue.writeTexture({texture},rgba,{bytesPerRow:w*4},[w,h]);
            return {texture,view:texture.createView()};
        },
        destroyTexture(resource) { resource.texture.destroy(); },
        submit,
        listen,
        destroy() { ++revision;stream?.close();device.destroy(); }
    };
}

export async function createPainter(canvas, preference='auto') {
    if (!['auto','webgpu','webgl2'].includes(preference)) throw Error('Unknown renderer: '+preference);
    let device, destroyed=false;
    if (preference==='webgpu' || (preference==='auto' && navigator.gpu)) {
        // A canvas can acquire only one context type. Keep the original available
        // for WebGL if WebGPU fails after acquiring its presentation context.
        const candidate=canvas.cloneNode(false);
        try {
            device=await webgpuDevice(candidate,preference==='webgpu');
        } catch (error) {
            if (preference==='webgpu') throw error;
            console.warn('Could not initialize WebGPU; trying WebGL 2.',error.message);
        }
        if (device) {
            canvas.replaceWith(candidate);
            canvas=candidate;
            canvas.dataset.renderer='webgpu';
            device.lost.then(info=>{
                if (!destroyed) canvas.dispatchEvent(new CustomEvent('goobase-device-lost',{
                    detail:Error('WebGPU lost the graphics device. '+info.message)
                }));
            });
        }
    }
    if (!device) {
        const {webglDevice}=await import('./gl.js');
        device=await webglDevice(canvas);
        canvas.dataset.renderer='webgl2';
    }
    const glyphs=await openText(device).catch(error=>{destroyed=true;device.destroy();throw error;});
    let scene=null, model={}, redraw=0;
    let patches,indices,targets,bounds,resident,translation;
    // Keep only metadata for the last GPU upload. No borrowed WASM views
    // survive render, and a new source order always starts a new layer.
    function slide(next) {
        const w=canvas.clientWidth,h=canvas.clientHeight;
        const place=scrollLayer(next.items);
        if (!resident || next.display!==scene.display || resident.layer!==place?.layer || bounds[0]!==w || bounds[1]!==h) return;
        const {items,layer:{view,first},offset}=resident;
        const dy=offset-place.offset;
        if (items.length!==next.items.length || display.clipped(view,dy)) return;
        for(let i=first;i<items.length;i++) {
            const a=items[i], b=next.items[i];
            if (a.paintAt===undefined || a.paintAt!==b.paintAt || a.y+dy!==b.y) return;
            if (a.clip!==view && (a.clip.y+dy!==b.clip.y || a.clip.h!==b.clip.h)) return;
        }
        scene=next;
        translation=dy;
        return true;
    }
    function mount() {
        resident=translation=undefined;
        display.index(scene,indices,targets,...bounds);
    }
    function pick(x,y) {
        if (translation) {
            const v=resident.layer.view;
            if (x>=v.x && x<v.x+v.w && y>=v.y && y<v.y+v.h) {
                const local=y-translation;
                if (local>=v.y && local<v.y+v.h) return display.pick(x,local);
                // A newly exposed strip was outside the old hit bands.
                mount();
            }
        }
        return display.pick(x,y);
    }
    function canReuse(state) {
        return !patches && !state.drafts.size && !state.preedit && !display.editing(state.focus);
    }
    function schedule() {
        if (translation!==undefined) mount();
        resident=undefined;
        if(!redraw && !destroyed) redraw=requestAnimationFrame(()=>{redraw=0; if(scene) render();});
    }
    const display=displayList(glyphs);
    let images=new Images(device,schedule);
    const suspend=event=>event.preventDefault();
    function restore() {
        try {
            device=device.restore();
            glyphs.reset(device);
            images=new Images(device,schedule);
            schedule();
        } catch(detail) {
            canvas.dispatchEvent(new CustomEvent('goobase-device-lost',{detail}));
        }
    }
    if(device.restore) {
        canvas.addEventListener('webglcontextlost',suspend);
        canvas.addEventListener('webglcontextrestored',restore);
    }
    function index(next,ids,hits) {
        scene=next; indices=ids; targets=hits; patches=null;
        const w=canvas.clientWidth,h=canvas.clientHeight;
        bounds=[w,h];
        mount();
    }
    device.listen?.(schedule);
    window.addEventListener('online',schedule);

    function render() {
        if(destroyed || device.suspended?.()) return;
        const width=canvas.clientWidth,height=canvas.clientHeight;
        if (!width||!height) return;
        const density=Math.min(devicePixelRatio||1,device.maxDimension/Math.max(width,height));
        const pw=Math.max(1,Math.round(width*density)), ph=Math.max(1,Math.round(height*density));
        if(canvas.width!==pw||canvas.height!==ph) {canvas.width=pw;canvas.height=ph;}
        if(width!==bounds[0]||height!==bounds[1]) index(scene,indices,targets);
        let frame;
        if (translation!==undefined && canReuse(model) && resident.hover===model.hover &&
            resident.focus===model.focus && resident.keyboard===model.keyboard && resident.reduce===motion.matches &&
            resident.pressed===model.pressed && resident.pw===pw && resident.ph===ph &&
            Number.isInteger(translation*ph/height)) {
            frame=resident.frame;
            frame.dy=translation;
        } else {
            if (translation!==undefined) mount();
            frame=display.frame(model,patches,density,pw,ph,images);
            glyphs.publish();
            resident=undefined;
            const place=scrollLayer(scene.items);
            if (place && !frame.animated && canReuse(model)) {
                const {first,view}=place.layer;
                if (frame.runs.every(r=>!r.mesh && !r.snapshot && (r.last<first || r.first>=first))) {
                    for(const r of frame.runs) {
                        r.body=r.first>=first;
                        const c=r.clip;
                        r.local=r.body && (c.y!==view.y || c.h!==view.h);
                    }
                    resident={layer:place.layer,offset:place.offset,items:scene.items,pw,ph,reduce:motion.matches,
                        focus:model.focus,keyboard:model.keyboard,hover:model.hover,pressed:model.pressed,frame};
                }
            }
        }
        const bg=rgb(scene.background,0xffffff);
        device.submit(frame,width,height,pw,ph,bg<0?[0,0,0,0]:[(bg>>16)/255,(bg>>8&255)/255,(bg&255)/255,1],glyphs.texture,images.blank);
        frame.memory=null;
        if(frame.animated) schedule();
    }
    return {
        canvas,
        index,slide,pick,displayStats:display.stats,
        draw(state,marks) {model=state;patches=marks;render();},
        formatEdit:glyphs.formatEdit,scrollField:glyphs.scrollField,moveCaret:glyphs.moveCaret,caretHit(id,x,y,clip) {
            const dy=translation && indices.get(id)>=resident.layer.first?translation:0;
            return glyphs.caretHit(id,x,y-dy,{y:clip.y-dy,h:clip.h});
        },
        destroy() {
            destroyed=true;glyphs.clear();
            canvas.removeEventListener('webglcontextlost',suspend);
            canvas.removeEventListener('webglcontextrestored',restore);
            window.removeEventListener('online',schedule);
            cancelAnimationFrame(redraw);
            device.destroy();
        }
    };
}

import {vertex} from '../core.mjs';

function resize(canvas,w,h,dpr,limit=Infinity) {
    const scale=Math.min(dpr,2,limit/w,limit/h,Math.sqrt(3200000/(w*h)));
    const width=Math.max(1,Math.round(w*scale)),height=Math.max(1,Math.round(h*scale));
    if(canvas.width!==width) canvas.width=width;
    if(canvas.height!==height) canvas.height=height;
}

function link(gl, source) {
    const program=gl.createProgram();
    for (const [type,body] of [[gl.VERTEX_SHADER,vertex],[gl.FRAGMENT_SHADER,'#version 300 es\n'+source]]) {
        const shader=gl.createShader(type);
        gl.shaderSource(shader,body);
        gl.compileShader(shader);
        if (!gl.getShaderParameter(shader,gl.COMPILE_STATUS)) {
            const reason=gl.getShaderInfoLog(shader);
            gl.deleteShader(shader);
            gl.deleteProgram(program);
            throw Error(reason);
        }
        gl.attachShader(program,shader);
        gl.deleteShader(shader);
    }
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program,gl.LINK_STATUS)) {
        const reason=gl.getProgramInfoLog(program);
        gl.deleteProgram(program);
        throw Error(reason);
    }
    gl.useProgram(program);
    return program;
}

export function createPass(canvas, source, images) {
    const gl=canvas.getContext('webgl2',{alpha:false,antialias:false,depth:false,stencil:false});
    if (!gl) throw Error('WebGL 2 unavailable');
    const program=link(gl,source);
    const uniforms=Object.create(null);
    for (let i=0;i<gl.getProgramParameter(program,gl.ACTIVE_UNIFORMS);i++) {
        const {name}=gl.getActiveUniform(program,i);
        uniforms[name]=gl.getUniformLocation(program,name);
    }
    const textures=[];
    function close() {
        for(const texture of textures) gl.deleteTexture(texture);
        gl.useProgram(null);
        gl.deleteProgram(program);
    }
    try {
        for(const img of images) {
            const tex=gl.createTexture();
            textures.push(tex);
            gl.bindTexture(gl.TEXTURE_2D,tex);
            gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,img);
            gl.generateMipmap(gl.TEXTURE_2D);
            gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE);
            gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE);
            gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR_MIPMAP_LINEAR);
        }
        if(gl.getError()!==gl.NO_ERROR) throw Error('WebGL texture upload failed');
    } catch(error) {close(); throw error;}
    return {
        backend:'webgl2',close,
        resize(w,h,dpr) {
            resize(canvas,w,h,dpr);
            gl.viewport(0,0,canvas.width,canvas.height);
        },
        paint(packet) {
            for(const [slot,{texture,uniform}] of packet.samplers.entries()) {
                gl.activeTexture(gl.TEXTURE0+slot);
                gl.bindTexture(gl.TEXTURE_2D,textures[texture]);
                gl.uniform1i(uniforms[uniform],slot);
            }
            for(const [name,v] of Object.entries(packet.uniforms)) {
                if(uniforms[name]) gl['uniform'+v.length+'fv'](uniforms[name],v);
            }
            gl.drawArrays(gl.TRIANGLES,0,3);
        }
    };
}

// WGSL is a separate manifest variant. Preserve the same full-screen triangle,
// top-left UVs, named uniforms and texture ordering as the GLSL packet.
const triangle=`
struct Vertex { @builtin(position) p:vec4f, @location(0) uv:vec2f }
@vertex fn main(@builtin(vertex_index) i:u32)->Vertex {
    let p=vec2f(f32((i<<1u)&2u),f32(i&2u));
    return Vertex(vec4f(p*2.-1.,0.,1.),vec2f(p.x,1.-p.y));
}`;

export async function createWebGPU(canvas,{source,uniforms=[],samplers=0},images,lost) {
    const gpu=globalThis.navigator?.gpu;
    const adapter=await gpu?.requestAdapter();
    if(!adapter) throw Error('WebGPU adapter unavailable');
    if(!Array.isArray(uniforms) || !Number.isInteger(samplers) || samplers<0 ||
        samplers>adapter.limits.maxSampledTexturesPerShaderStage ||
        uniforms.length*16>adapter.limits.maxUniformBufferBindingSize) throw Error('Invalid WGSL bindings');
    const device=await adapter.requestDevice();
    let context,closed=false;
    function close() {
        if(closed) return;
        closed=true;
        context?.unconfigure();
        device.destroy();
    }
    try {
        device.pushErrorScope('validation');
        device.pushErrorScope('out-of-memory');
        const format=gpu.getPreferredCanvasFormat();
        const bindings=[],entries=[];
        function bind(binding,layout,resource) {
            bindings.push({binding,visibility:GPUShaderStage.FRAGMENT,...layout});
            if(resource) entries.push({binding,resource});
        }
        const data=new Float32Array(uniforms.length*4);
        const buffer=data.length && device.createBuffer({size:data.byteLength,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST});
        if(buffer) bind(0,{buffer:{}},{buffer});
        if(samplers) bind(1,{sampler:{}},device.createSampler({magFilter:'linear',minFilter:'linear'}));
        for(let i=0;i<samplers;i++) bind(i+2,{texture:{}});
        const layout=device.createBindGroupLayout({entries:bindings});
        const pipeline=await device.createRenderPipelineAsync({
            layout:device.createPipelineLayout({bindGroupLayouts:[layout]}),
            vertex:{module:device.createShaderModule({code:triangle}),entryPoint:'main'},
            fragment:{module:device.createShaderModule({code:source}),entryPoint:'main',targets:[{format}]}
        });
        const views=samplers?images.map(source=>{
            const size=[source.naturalWidth,source.naturalHeight];
            const usage=GPUTextureUsage.TEXTURE_BINDING|GPUTextureUsage.COPY_DST|GPUTextureUsage.RENDER_ATTACHMENT;
            const texture=device.createTexture({size,format:'rgba8unorm',usage});
            device.queue.copyExternalImageToTexture({source},{texture},size);
            return texture.createView();
        }):[];
        context=canvas.getContext('webgpu');
        if(!context) throw Error('WebGPU canvas unavailable');
        context.configure({device,format,alphaMode:'opaque'});
        const errors=await Promise.all([device.popErrorScope(),device.popErrorScope()]);
        for(const error of errors) if(error) throw Error(error.message);
        device.lost.then(info=>{if(!closed) lost(info.message||'WebGPU device lost');});
        device.addEventListener('uncapturederror',e=>{if(!closed) lost(e.error.message);});
        let group;
        const bound=[];
        return {
            backend:'webgpu',close,
            resize(w,h,dpr){resize(canvas,w,h,dpr,device.limits.maxTextureDimension2D);},
            paint(packet) {
                if(buffer) {
                    data.fill(0);
                    for(let i=0;i<uniforms.length;i++) {
                        const value=packet.uniforms[uniforms[i]];
                        if(value) data.set(value,i*4);
                    }
                    device.queue.writeBuffer(buffer,0,data);
                }
                for(let i=0;i<samplers;i++) {
                    const view=views[packet.samplers[i]?.texture];
                    if(!view) throw Error('Missing WGSL sampler '+i);
                    if(bound[i]?.resource!==view) {
                        bound[i]={binding:i+2,resource:view};
                        group=null;
                    }
                }
                group??=device.createBindGroup({layout,entries:entries.concat(bound)});
                const encoder=device.createCommandEncoder();
                const view=context.getCurrentTexture().createView();
                const pass=encoder.beginRenderPass({colorAttachments:[{view,loadOp:'clear',storeOp:'store'}]});
                pass.setPipeline(pipeline);
                pass.setBindGroup(0,group);
                pass.draw(3);
                pass.end();
                device.queue.submit([encoder.finish()]);
            }
        };
    } catch(error) {close();throw error;}
}

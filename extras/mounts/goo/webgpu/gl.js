// The Slang vertex inputs read the same packed Quad records as Petafab and WebGPU.
const QUAD_BYTES = 80;
const PAGE_SIZE = 1024;
const ATTRIBUTES = [
    {location:0, size:4, offset:0},   // bounds
    {location:1, size:4, offset:16},  // UV bounds
    {location:2, size:4, offset:32},  // fill
    {location:3, size:4, offset:48},  // stroke
    {location:4, size:2, offset:64},  // radius, border
    {location:5, size:2, offset:72, integer:true}, // page, material
];
const CORNERS = new Float32Array([0,0, 1,0, 1,1, 0,0, 1,1, 0,1]);

async function source(name) {
    const response = await fetch('./' + name + '.glsl');
    if (!response.ok) throw Error('Could not load the ' + name + ' WebGL shader: HTTP ' + response.status);
    return response.text();
}

function link(gl, vertex, fragment) {
    const program = gl.createProgram();
    const shaders = [];
    try {
        for (const [stage, code] of [[gl.VERTEX_SHADER, vertex], [gl.FRAGMENT_SHADER, fragment]]) {
            const shader = gl.createShader(stage);
            shaders.push(shader);
            gl.shaderSource(shader, code);
            gl.compileShader(shader);
            if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) throw Error(gl.getShaderInfoLog(shader));
            gl.attachShader(program, shader);
        }
        gl.linkProgram(program);
        if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw Error(gl.getProgramInfoLog(program));
        return program;
    } catch (error) {
        gl.deleteProgram(program);
        throw error;
    } finally {
        for (const shader of shaders) gl.deleteShader(shader);
    }
}

export async function webglDevice(canvas) {
    const gl = canvas.getContext('webgl2', {
        alpha:true, premultipliedAlpha:true, antialias:false, depth:true, stencil:false,
    });
    if (!gl) throw Error('This browser could not create a WebGL 2 context.');
    return install(gl, ...await Promise.all([source('vertex'), source('fragment')]));
}

// A restored context has no valid GPU objects. Keep the shader pair so
// rebuilding it doesn't depend on connectivity after a background suspend.
function install(gl, vertex, fragment) {
    // A fetch started before suspend may finish after this generation ends.
    let retired=false;
    const program = link(gl, vertex, fragment);
    gl.useProgram(program);
    const blockCount = gl.getProgramParameter(program, gl.ACTIVE_UNIFORM_BLOCKS);
    if (blockCount !== 1) throw Error('The WebGL atlas shader must expose the 16-byte viewport uniform block.');
    gl.uniformBlockBinding(program, 0, 0);
    const uniforms = [gl.createBuffer(), gl.createBuffer()];
    for (const buffer of uniforms) {
        gl.bindBuffer(gl.UNIFORM_BUFFER, buffer);
        gl.bufferData(gl.UNIFORM_BUFFER, 16, gl.DYNAMIC_DRAW);
    }
    for (let i = 0; i < gl.getProgramParameter(program, gl.ACTIVE_UNIFORMS); i++) {
        const u = gl.getActiveUniform(program, i);
        if (u.type===gl.UNSIGNED_INT_SAMPLER_2D) gl.uniform1i(gl.getUniformLocation(program,u.name),2);
        if (u.type === gl.SAMPLER_2D_ARRAY || u.type === gl.SAMPLER_2D) {
            gl.uniform1i(gl.getUniformLocation(program, u.name), u.type === gl.SAMPLER_2D_ARRAY ? 0 : 1);
        }
    }

    const vao = gl.createVertexArray();
    gl.bindVertexArray(vao);
    const corners = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, corners);
    gl.bufferData(gl.ARRAY_BUFFER, CORNERS, gl.STATIC_DRAW);
    gl.enableVertexAttribArray(6);
    gl.vertexAttribPointer(6, 2, gl.FLOAT, false, 0, 0);
    const quads = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, quads);
    for (const {location} of ATTRIBUTES) {
        gl.enableVertexAttribArray(location);
        gl.vertexAttribDivisor(location, 1);
    }
    const copyFramebuffer = gl.createFramebuffer();
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    const textures = new Set();
    let capacity = 0;
    let backdrop, snapshotWidth, snapshotHeight;
    const viewport = new Float32Array(4);
    let bound;

    function texture(target) {
        const handle = gl.createTexture();
        textures.add(handle);
        gl.bindTexture(target, handle);
        gl.texParameteri(target, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
        gl.texParameteri(target, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
        gl.texParameteri(target, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
        gl.texParameteri(target, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
        return handle;
    }

    function destroyTexture(handle) {
        if (textures.delete(handle)) gl.deleteTexture(handle);
    }

    function createGlyphTexture(layers, oldTexture, oldLayers) {
        gl.activeTexture(gl.TEXTURE0);
        const handle = texture(gl.TEXTURE_2D_ARRAY);
        gl.texStorage3D(gl.TEXTURE_2D_ARRAY, 1, gl.R8, PAGE_SIZE, PAGE_SIZE, layers);
        if (oldTexture) {
            gl.bindFramebuffer(gl.READ_FRAMEBUFFER, copyFramebuffer);
            try {
                for (let layer = 0; layer < oldLayers; layer++) {
                    gl.framebufferTextureLayer(gl.READ_FRAMEBUFFER, gl.COLOR_ATTACHMENT0, oldTexture, 0, layer);
                    if (gl.checkFramebufferStatus(gl.READ_FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE) {
                        throw Error('Could not copy a retained WebGL glyph page.');
                    }
                    gl.copyTexSubImage3D(gl.TEXTURE_2D_ARRAY, 0, 0, 0, layer, 0, 0, PAGE_SIZE, PAGE_SIZE);
                }
            } catch (error) {
                destroyTexture(handle);
                throw error;
            } finally {
                gl.framebufferTextureLayer(gl.READ_FRAMEBUFFER, gl.COLOR_ATTACHMENT0, null, 0, 0);
                gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null);
            }
        }
        return handle;
    }

    function writeGlyph(handle, x, y, layer, width, height, bytes) {
        gl.activeTexture(gl.TEXTURE0);
        gl.bindTexture(gl.TEXTURE_2D_ARRAY, handle);
        gl.texSubImage3D(gl.TEXTURE_2D_ARRAY, 0, x, y, layer, width, height, 1, gl.RED, gl.UNSIGNED_BYTE, bytes);
    }

    function createImage(width, height, rgba) {
        if (retired) return null;
        gl.activeTexture(gl.TEXTURE1);
        const handle = texture(gl.TEXTURE_2D);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, width, height, 0, gl.RGBA, gl.UNSIGNED_BYTE, rgba ?? null);
        return handle;
    }

    let modelProgram, pose;
    const meshes=[];
    async function createMesh(vertices,indices) {
        if (retired) return null;
        if (!modelProgram) {
            const shaders=await Promise.all([source('model-vertex'),source('model-fragment')]);
            if (retired) return null;
            if (!modelProgram) {
                modelProgram=link(gl,...shaders);
                gl.uniformBlockBinding(modelProgram,0,1);
                pose=gl.createBuffer();
                gl.bindBuffer(gl.UNIFORM_BUFFER,pose);
                gl.bufferData(gl.UNIFORM_BUFFER,48,gl.DYNAMIC_DRAW);
                gl.bindBufferBase(gl.UNIFORM_BUFFER,1,pose);
            }
        }
        const mesh={vao:gl.createVertexArray(),v:gl.createBuffer(),i:gl.createBuffer(),count:indices.length};
        gl.bindVertexArray(mesh.vao);
        gl.bindBuffer(gl.ARRAY_BUFFER,mesh.v);
        gl.bufferData(gl.ARRAY_BUFFER,vertices,gl.STATIC_DRAW);
        for (const slot of [0,1]) {
            gl.enableVertexAttribArray(slot);
            gl.vertexAttribPointer(slot,4,gl.FLOAT,false,16,slot*vertices.byteLength/2);
        }
        gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER,mesh.i);
        gl.bufferData(gl.ELEMENT_ARRAY_BUFFER,indices,gl.STATIC_DRAW);
        gl.bindVertexArray(vao);
        meshes.push(mesh);
        return mesh;
    }

    function submit(frame, width, height, pw, ph, clearRGBA, atlasTexture, blankImage) {
        gl.viewport(0, 0, pw, ph);
        gl.disable(gl.SCISSOR_TEST);
        gl.clearColor(...clearRGBA);
        gl.clear(gl.COLOR_BUFFER_BIT);
        if (backdrop && (pw!==snapshotWidth || ph!==snapshotHeight || !frame.runs.some(r=>r.snapshot))) {
            destroyTexture(backdrop);
            backdrop=null;
        }
        if (!frame.runs.length) return;
        if (viewport[0] !== Math.fround(2 / width) || viewport[1] !== Math.fround(2 / height)) {
            viewport.set([2 / width, 2 / height, 0, 0]);
            for (const buffer of uniforms) {
                gl.bindBuffer(gl.UNIFORM_BUFFER, buffer);
                gl.bufferSubData(gl.UNIFORM_BUFFER, 0, viewport);
            }
        } else if (frame.dy) {
            viewport[3] = frame.dy;
            gl.bindBuffer(gl.UNIFORM_BUFFER, uniforms[1]);
            gl.bufferSubData(gl.UNIFORM_BUFFER, 12, viewport, 3, 1);
        }
        gl.bindBuffer(gl.ARRAY_BUFFER, quads);
        const bytes = frame.count * QUAD_BYTES;
        if (capacity < bytes) {
            capacity = 2 ** Math.ceil(Math.log2(bytes));
            gl.bufferData(gl.ARRAY_BUFFER, capacity, gl.DYNAMIC_DRAW);
        }
        if (frame.memory) gl.bufferSubData(gl.ARRAY_BUFFER, 0, frame.memory);
        gl.activeTexture(gl.TEXTURE0);
        gl.bindTexture(gl.TEXTURE_2D_ARRAY, atlasTexture);
        gl.activeTexture(gl.TEXTURE1);
        gl.enable(gl.SCISSOR_TEST);
        const sx = pw / width, sy = ph / height;
        for (const run of frame.runs) {
            const dy = run.body ? frame.dy : 0;
            const buffer = uniforms[dy ? 1 : 0];
            if (bound !== buffer) {
                gl.bindBufferBase(gl.UNIFORM_BUFFER, 0, buffer);
                bound = buffer;
            }
            const c = run.clip, top=c.y+(run.local?dy:0);
            const x = Math.max(0, Math.round(c.x * sx)), y = Math.max(0, Math.round(top * sy));
            const right = Math.min(pw, Math.round((c.x + c.w) * sx));
            const bottom = Math.min(ph, Math.round((top + c.h) * sy));
            if (right <= x || bottom <= y) continue;
            gl.scissor(x, ph - bottom, right - x, bottom - y);
            if (run.mesh) {
                gl.enable(gl.DEPTH_TEST);
                gl.clear(gl.DEPTH_BUFFER_BIT);
                gl.useProgram(modelProgram);
                gl.bindBuffer(gl.UNIFORM_BUFFER,pose);
                gl.bufferSubData(gl.UNIFORM_BUFFER,0,run.root);
                gl.bindVertexArray(run.mesh.vao);
                gl.drawElements(gl.TRIANGLES,run.mesh.count,gl.UNSIGNED_INT,0);
                gl.bindVertexArray(vao);
                gl.useProgram(program);
                gl.disable(gl.DEPTH_TEST);
                continue;
            }
            if (run.snapshot) {
                if (!backdrop) {
                    backdrop=texture(gl.TEXTURE_2D);
                    snapshotWidth=pw;
                    snapshotHeight=ph;
                    gl.texStorage2D(gl.TEXTURE_2D,1,gl.RGBA8,pw,ph);
                } else gl.bindTexture(gl.TEXTURE_2D,backdrop);
                gl.copyTexSubImage2D(gl.TEXTURE_2D,0,0,0,0,0,pw,ph);
            } else gl.bindTexture(gl.TEXTURE_2D, run.image || blankImage);
            // WebGL 2 has no base-instance argument. Offset the instance attributes
            // to this draw's first record; the buffer upload stays shared by all runs.
            const base = run.start * QUAD_BYTES;
            for (const a of ATTRIBUTES) {
                if (a.integer) gl.vertexAttribIPointer(a.location, a.size, gl.UNSIGNED_INT, QUAD_BYTES, base + a.offset);
                else gl.vertexAttribPointer(a.location, a.size, gl.FLOAT, false, QUAD_BYTES, base + a.offset);
            }
            gl.drawArraysInstanced(gl.TRIANGLES, 0, 6, run.count);
        }
    }

    function destroy() {
        retired=true;
        for (const mesh of meshes) {
            gl.deleteVertexArray(mesh.vao);
            gl.deleteBuffer(mesh.v);
            gl.deleteBuffer(mesh.i);
        }
        if (modelProgram) {
            gl.deleteBuffer(pose);
            gl.deleteProgram(modelProgram);
        }
        for (const tex of textures) gl.deleteTexture(tex);
        textures.clear();
        gl.deleteFramebuffer(copyFramebuffer);
        gl.deleteVertexArray(vao);
        for (const buffer of [quads, corners, ...uniforms]) gl.deleteBuffer(buffer);
        gl.deleteProgram(program);
    }

    gl.activeTexture(gl.TEXTURE2);
    const paths=texture(gl.TEXTURE_2D);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.NEAREST);
    gl.texStorage2D(gl.TEXTURE_2D,1,gl.RGBA32UI,1024,512);
    gl.activeTexture(gl.TEXTURE0);
    const dims = gl.getParameter(gl.MAX_VIEWPORT_DIMS);
    return {
        suspended:()=>gl.isContextLost(),
        restore() {retired=true;return install(gl,vertex,fragment);},
        maxDimension:Math.min(gl.getParameter(gl.MAX_RENDERBUFFER_SIZE), dims[0], dims[1]),
        writePaths(x,y,w,h,data) {
            gl.activeTexture(gl.TEXTURE2);
            gl.bindTexture(gl.TEXTURE_2D,paths);
            gl.texSubImage2D(gl.TEXTURE_2D,0,x,y,w,h,gl.RGBA_INTEGER,gl.UNSIGNED_INT,data);
        },
        createGlyphTexture, writeGlyph, createImage, createMesh, destroyTexture, submit, destroy,
    };
}

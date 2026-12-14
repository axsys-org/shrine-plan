import {PAGE, AtlasFull, GlyphAtlas, Images, fontSpec, loadFonts} from './atlas.js';

const NONE=[0,0,0,0], UNIT=[0,0,1,1], TAU=2*Math.PI;
const colors=new Map();
function rgba(value,opacity=1) {
    if (!value || value==='none' || value==='transparent') return NONE;
    let c=colors.get(value);
    if (!c) {
        const rgb=Number.parseInt(value.slice(1),16);
        c=[(rgb>>>16 & 255)/255,(rgb>>>8 & 255)/255,(rgb & 255)/255,1];
        colors.set(value,c);
    }
    return opacity===1 ? c : [c[0]*opacity,c[1]*opacity,c[2]*opacity,opacity];
}
function intersect(a,b) {
    const x=Math.max(a.x,b.x),y=Math.max(a.y,b.y);
    return {x,y,w:Math.max(0,Math.min(a.x+a.w,b.x+b.w)-x),h:Math.max(0,Math.min(a.y+a.h,b.y+b.h)-y)};
}
export function editable(i) {
    return i && (['input','otp-input','editor','textarea'].includes(i.kind)||(i.kind==='combobox'&&i.searchable!==false&&i.expanded));
}
export function sliderInset(k,n) {
    return k.thumbInset(n.w,n.h,n.style==='base'||n.style==='component-slider');
}
async function shader(device,name) {
    const res=await fetch('./'+name+'.wgsl');
    if (!res.ok) throw Error('Missing '+name+' shader: '+res.status);
    const module=device.createShaderModule({label:'Goobase '+name,code:await res.text()});
    const errors=(await module.getCompilationInfo()).messages.filter(m=>m.type==='error');
    if (errors.length) throw Error(errors.map(e=>name+':'+e.lineNum+' '+e.message).join('\n'));
    return module;
}

// The pointer, selection fill and caret all use the same fractional line breaks.
class FieldLayout {
    constructor(value,font,density,width,spacing,atlas) {
        Object.assign(this,{value,font,density,width,spacing,atlas});
        this.rows=[];
        this.first=0;
        this.generator=this.lines();
    }
    advance(ch) {
        return this.atlas.get(ch,this.font).advance/this.density+this.spacing;
    }
    *lines() {
        let start=0,number=0,used=0,continued=false;
        for (let at=0;at<this.value.length;) {
            const ch=String.fromCodePoint(this.value.codePointAt(at));
            if (ch==='\n') {
                yield {start,end:at,number,continued,softEnd:false};
                at++;start=at;number++;used=0;continued=false;
                continue;
            }
            if (this.width!==Infinity) {
                const advance=this.advance(ch);
                if (at>start && used+advance>this.width) {
                    yield {start,end:at,number,continued,softEnd:true};
                    start=at;used=0;continued=true;
                }
                used+=advance;
            }
            at+=ch.length;
        }
        yield {start,end:this.value.length,number,continued,softEnd:false};
    }
    row(index) {
        while (this.rows.length<=index && this.generator) {
            const step=this.generator.next();
            if (step.done) this.generator=null;
            else this.rows.push(step.value);
        }
        return this.rows[index];
    }
    rowAt(caret,upstream) {
        let row=this.row(Math.max(0,this.rows.length-1));
        const before=r=>r.end<caret || (r.end===caret && r.softEnd && !upstream);
        while (row && before(row)) row=this.row(this.rows.length);
        let low=0,high=this.rows.length-1;
        while (low<high) {
            const mid=(low+high)>>>1;
            if (before(this.rows[mid])) low=mid+1; else high=mid;
        }
        return low;
    }
    *stops(row) {
        let index=row.start,x=0;
        yield {index,x};
        while (index<row.end) {
            const ch=String.fromCodePoint(this.value.codePointAt(index));
            x+=this.advance(ch);
            index+=ch.length;
            yield {index,x};
        }
    }
    move(caret,upstream,key,column) {
        const number=this.rowAt(caret,upstream), from=this.row(number);
        if (key==='Home') return {index:from.start,upstream:false};
        if (key==='End') return {index:from.end,upstream:from.softEnd};
        if (column===undefined) {
            for (const stop of this.stops(from)) {
                column=stop.x;
                if (stop.index>=caret) break;
            }
        }
        const target=this.row(number+(key==='Up'?-1:1));
        if (!target) return {index:key==='Up'?0:this.value.length,upstream:false,column};
        let best={index:target.start,x:0};
        for (const stop of this.stops(target)) {
            if (this.atlas.geometry.before(column,best.x,stop.x)) break;
            best=stop;
        }
        return {index:best.index,upstream:target.softEnd && best.index===target.end,column};
    }
    scroll(delta) {
        const first=Math.max(0,this.first+delta);
        this.row(first+this.capacity-1);
        const next=Math.min(first,Math.max(0,this.rows.length-this.capacity));
        if (next===this.first) return false;
        this.first=next;
        return true;
    }
}
class Frame {
    constructor(atlas,images,viewport,density,pixelWidth,pixelHeight,model,memory,epochs,fields) {
        Object.assign(this,{atlas,images,viewport,density,model,memory,epochs,fields});
        this.scaleX=pixelWidth/viewport.w;
        this.scaleY=pixelHeight/viewport.h;
        this.now=performance.now();
        this.reduceMotion=matchMedia('(prefers-reduced-motion: reduce)').matches;
        this.f=new Float32Array(this.memory);
        this.u=new Uint32Array(this.memory);
        this.count=0;
        this.runs=[];
        this.stops=new Map();
        this.animated=false;
    }
    quad(x,y,w,h,fill,stroke=fill,radius=0,border=0,type=0,uv=NONE,page=0,image=null) {
        if (!(w>0 && h>0 && this.clip.w>0 && this.clip.h>0)) return;
        if ((this.count+1)*80>this.memory.byteLength) {
            const old=this.u;
            this.memory=new ArrayBuffer(this.memory.byteLength*2);
            this.u=new Uint32Array(this.memory);
            this.u.set(old);
            this.f=new Float32Array(this.memory);
        }
        const k=this.count*20;
        this.f.set([x,y,x+w,y+h],k);this.f.set(uv,k+4);
        this.f.set(fill,k+8); this.f.set(stroke,k+12);
        this.f[k+16]=radius;this.f[k+17]=border;this.u[k+18]=page;this.u[k+19]=type;
        const prev=this.runs.at(-1), c=this.clip;
        if (prev && prev.image===image && c.x===prev.clip.x && c.y===prev.clip.y && c.w===prev.clip.w && c.h===prev.clip.h) {
            prev.count++;
        } else this.runs.push({clip:c,start:this.count,count:1,image});
        this.count++;
    }
    surface(i) {
        const image=this.images.material(i.surfaceMap);
        if(!image && i.surfaceMap!=='prism') return null;
        let angle=(i.lightAngle||0)*TAU/360;
        if(i.lightPeriodMs>0 && !this.reduceMotion) {
            angle+=TAU*(this.now%i.lightPeriodMs)/i.lightPeriodMs;
            this.animated=true;
        }
        const hot=i.surfaceInk?0:this.model.pressed===i.id?-1:this.model.hover===i.id?1:0;
        return {image,pose:[i.x,i.y,i.surfaceScale||256,angle],info:[i.w,i.h,image?1:0,hot]};
    }
    background(i) {
        const focus=this.model.focus===(i.focusFor || i.id) && this.model.keyboard && i.focusStroke!=='none' && i.focusStroke!=='transparent';
        const fill=rgba(i.id===this.model.pressed&&i.pressedFill ? i.pressedFill:i.fill, i.fillOpacity??1);
        const stroke=focus ? rgba(i.focusStroke||'#638052') : i.stroke && i.stroke!=='none' ? rgba(i.stroke,i.kind==='band'?i.endOpacity??1:1):fill;
        if (!fill[3]&&!stroke[3]) return;
        if (i.surfaceMap && !i.surfaceInk) {
            const m=this.surface(i);
            if(m) {
                this.quad(i.x,i.y,i.w,i.h,m.pose,stroke,i.radius||0,focus?Math.max(1,i.border||0):i.border||0,12,m.info,0,m.image);
                return;
            }
        }
        let type=0, uv=NONE, radius=i.radius||0;
        if (i.shadowSigma>0) {type=10;uv=[i.shadowSigma,0,0,0];}
        else if (i.kind==='band') {type=8;uv=[i.topLeft||0,i.topRight||0,i.bottomLeft??1,i.bottomRight??1];}
        else if (i.kind==='arc') {
            type=7;const a=TAU*(i.startTurn||0),b=TAU*(i.endTurn??1);
            uv=[Math.cos(a),Math.sin(a),-Math.cos(b),-Math.sin(b)];radius=(b-a)/TAU;
        } else if (i.endFill) {type=2;uv=[...rgba(i.endFill).slice(0,3),i.fillStop];}
        this.quad(i.x,i.y,i.w,i.h,fill,stroke,radius,focus?Math.max(1,i.border||0):i.border||0,type,uv);
    }
    text(i,value,x,base,width,options={}) {
        if (value==null) return;
        const text=String(value), size=i.size||14;
        // The coverage cache uses a few physical sizes. Positions and hit stops remain logical.
        const target=size*this.density;
        const mask=i.surfaceInk ? this.atlas.geometry.mask(target) : target;
        const font=fontSpec(i,mask);
        const density=mask===target?this.density:mask/size, scale=target/mask;
        const spacing=i.letterSpacing||0;
        // Keep joining and mixed-direction text together for the platform shaper.
        // Ordinary runs use reusable per-character coverage masks across all widgets.
        const shaped=!options.edit && /[\u0590-\u08ff\u0900-\u0dff]/u.test(text) && text.length*mask<900;
        const units=shaped?[text]:text;
        const records=[];
        let measured=0;
        for (const ch of units) {
            const g=this.atlas.get(options.masked?'•':ch,font);
            records.push([ch,g]);
            measured+=g.advance/density+spacing;
        }
        if (records.length) measured-=spacing;
        const ratio=width>=0 && measured>0 ? width/measured : 1;
        if (i.textEnd) x-=measured*ratio;
        if (i.inputAlignment) {
            const slack=Math.max(0,i.w-2*(x-i.x)-measured*ratio);
            x+=i.inputAlignment==='center'?slack/2:slack;
        }
        const active=options.edit&&this.model.focus===i.id;
        const anchor=this.model.anchor??0,caret=this.model.caret??0;
        const offset=options.offset||0, start=Math.min(anchor,caret),end=Math.max(anchor,caret);
        if (active && !i.multiline && i.kind!=='editor'&&i.kind!=='textarea') {
            let prefix=offset,cursor=x;
            for(const [ch,g] of records) {
                if(prefix>=caret) break;
                prefix+=ch.length;cursor+=(g.advance/density+spacing)*ratio;
            }
            x-=Math.max(0,cursor-(i.x+i.w-5));
        }
        const ink=rgba(options.placeholder?'#737373':(i.ink||'#273128'));
        const stops=[];
        let at=offset;
        if (options.edit) stops.push([x,at]);
        const shimmer=i.shimmer;
        let type=1,highlight=NONE,radius=0;
        if (shimmer?.periodMs && !this.reduceMotion) {
            if (!this.epochs.has(i.id)) this.epochs.set(i.id,this.now);
            const elapsed=shimmer.once?this.now-this.epochs.get(i.id):this.now;
            if (!shimmer.once || elapsed<shimmer.periodMs) {
                const phase=(elapsed%shimmer.periodMs)/shimmer.periodMs;
                this.animated=true;type=9;radius=shimmer.halfWidth;
                const pad=radius+.05*i.w;
                highlight=[...rgba(shimmer.highlight).slice(0,3),i.x-pad+(i.w+2*pad)*(shimmer.reverse?1-phase:phase)];
            }
        }
        const surface=i.surfaceInk && i.surfaceMap && this.surface(i);
        for(const [ch,g] of records) {
            const advance=(g.advance/density+spacing)*ratio;
            if(active&&at>=start&&at<end) this.quad(x,base-size,advance,size*1.18,rgba(surface?'#263ea5':'#c5d9ec'));
            if (g.w) {
                // Snap the bitmap origin in the actual backing store. Keep x and advance
                // fractional for shaping, wrapping, selection and the next glyph.
                const left=Math.round(x*this.scaleX+g.dx*scale*ratio)/this.scaleX;
                const top=Math.round(base*this.scaleY+g.dy*scale)/this.scaleY;
                this.quad(left,top,g.w*scale*ratio/this.scaleX,g.h*scale/this.scaleY,
                    surface?surface.pose:ink,surface?surface.info:highlight,radius,0,surface?13:type,g.uv,g.page,surface?.image);
            }
            x+=advance; at+=ch.length;
            if(options.edit) stops.push([x,at]);
        }
        if (options.edit) {
            if(!this.stops.has(i.id)) this.stops.set(i.id,[]);
            this.stops.get(i.id).push({top:base-size,bottom:base+size*.25,stops,softEnd:options.softEnd});
            const oppositeEdge=(caret===at && options.softEnd && !this.model.caretUpstream)
                || (caret===offset && options.continued && this.model.caretUpstream);
            if(active && at>=caret && caret>=offset && !oppositeEdge) {
                const nearest=stops.find(s=>s[1]>=caret);
                if(nearest) this.quad(nearest[0],base-size,1,size*1.15,rgba(i.ink||'#171717'));
            }
        }
    }
    field(i) {
        const draft=this.model.drafts?.get?.(i.id);
        const value=String(draft??i.value??'');
        const lines=i.lines||[], size=i.size||14;
        const saved=this.clip;
        this.clip=intersect(saved,i);
        if (i.multiline||i.kind==='editor'||i.kind==='textarea') {
            const editor=i.kind==='editor', x=i.x+(editor?56:8), top=i.y+(editor?10:6), pitch=size*(editor?1.6:1.35);
            const width=i.multiline && !i.documentNoWrap ? Math.max(1,i.w-(x-i.x)-8) : Infinity;
            const font=fontSpec(i,size*this.density),spacing=i.letterSpacing || 0;
            let layout=this.fields.get(i.id);
            if (!layout || layout.value!==value || layout.font!==font || layout.width!==width ||
                layout.density!==this.density || layout.spacing!==spacing) {
                const previous=layout;
                layout=new FieldLayout(value,font,this.density,width,spacing,this.atlas);
                layout.first=previous?.first || 0;
                this.fields.set(i.id,layout);
            }
            layout.capacity=Math.max(1,Math.floor((i.y+i.h-top)/pitch));
            const active=this.model.focus===i.id;
            if (active && (layout.caret!==this.model.caret || layout.upstream!==this.model.caretUpstream || !layout.active)) {
                const row=layout.rowAt(this.model.caret,this.model.caretUpstream);
                layout.first=Math.max(row-layout.capacity+1,Math.min(row,layout.first));
                layout.caret=this.model.caret;
                layout.upstream=this.model.caretUpstream;
            }
            layout.active=active;
            layout.scroll(0);
            for (let n=0;top+n*pitch<i.y+i.h;n++) {
                const row=layout.row(layout.first+n);
                if (!row) break;
                const base=top+n*pitch+size;
                if (editor && !row.continued) this.text({...i,ink:'#737373'},String(row.number+1+(i.documentRow||0)),i.x+9,base,-1);
                this.text(i,value.slice(row.start,row.end),x,base,-1,{edit:true,offset:row.start,
                    continued:row.continued,softEnd:row.softEnd});
            }
            if (!value&&i.placeholder) this.text(i,i.placeholder,x,top+size,-1,{placeholder:true});
        } else {
            const line=lines[0], x=line?.x??i.x+8, base=line?.baseline??i.y+(i.h+size*.72)/2;
            this.text(i,value,x,base,-1,{edit:true,masked:i.masked});
            if (!value&&i.placeholder) this.text(i,i.placeholder,x,base,-1,{placeholder:true});
        }
        this.clip=saved;
    }
    item(i) {
        if(!(i.w>0&&i.h>0)) return;
        this.clip=i.clip?intersect(this.viewport,i.clip):this.viewport;
        const pad=3*(i.shadowSigma||0);
        if (i.x+i.w+pad<=this.clip.x||i.x-pad>=this.clip.x+this.clip.w||
            i.y+i.h+pad<=this.clip.y||i.y-pad>=this.clip.y+this.clip.h) return;
        if (this.model.hover===i.id && (i.hoverFill || i.hoverInk)) {
            i={...i,fill:i.hoverFill ?? i.fill,ink:i.hoverInk ?? i.ink};
        }
        this.background(i);
        if(i.kind==='image') {
            const mesh=i.style==='model' && this.images.mesh(i.value);
            const image=mesh || this.images.get(i.value);
            if(image) {
                const poster=i.style==='model'&&!mesh;
                let turns=poster?0:i.rotateTurns||0;
                if(!poster&&i.spin?.periodMs&&!this.reduceMotion) {
                    let t=(this.now%i.spin.periodMs)/i.spin.periodMs;
                    if(i.spin.curve==='bounce') t=2*Math.min(t,1-t);
                    if(i.spin.curve==='ease'||i.spin.curve==='bounce') t=t<.5?2*t*t:1-2*(1-t)*(1-t);
                    if(i.spin.curve==='quint') t=1-(1-t)**5;
                    turns+=t;this.animated=true;
                }
                if(mesh) {
                    const {w,h}=this.viewport;
                    const albedo=rgba(i.ink).map(v=>v<=.04045?v/12.92:((v+.055)/1.055)**2.4);
                    albedo[3]=i.modelFilm||0;
                    const root=new Float32Array([turns*TAU,(i.modelPitch||0)*TAU/360,i.modelScale||1,i.w/i.h,
                        ...albedo,(2*i.x+i.w)/w-1,1-(2*i.y+i.h)/h,i.w/w,-i.h/h]);
                    this.runs.push({clip:intersect(this.clip,i),mesh,root});
                    return;
                }
                const rot=turns?[Math.cos(TAU*turns),Math.sin(TAU*turns),0,1]:NONE;
                this.quad(i.x,i.y,i.w,i.h,i.style==='image-mask'?rgba(i.ink||'#171717'):NONE,
                    rot,i.radius||0,0,4,UNIT,0,image);
                return;
            }
        } else if(i.style==='component-check-mark') {
            this.quad(i.x,i.y,i.w,i.h,rgba(i.ink||'#171717',i.fillOpacity??1),NONE,0,0,6);
            return;
        } else if(i.style==='prepared-choice') return;
        else if (i.style==='base' && (i.kind==='checkbox' || i.kind==='switch' || i.kind==='radio')) {
            const on=(this.model.drafts?.get?.(i.id) ?? i.value)==='true';
            const toggle=i.kind==='switch', radio=i.kind==='radio';
            const h=toggle?20:radio?14:16, w=toggle?36:h, x=i.x, y=i.y+(i.h-h)/2;
            const ink=rgba('#171717'), white=rgba('#ffffff');
            const fill=toggle?(on?ink:rgba('#d4d4d4')):(on && !radio?ink:white);
            this.quad(x,y,w,h,fill,ink,0,toggle?0:1);
            if (toggle) this.quad(x+(on?18:2),y+2,16,16,white);
            else if (radio && on) this.quad(x+4,y+4,6,6,ink);
            else if (on) this.quad(x+2,y+2,w-4,h-4,white,NONE,0,0,5);
            else if (i.value==='mixed') this.quad(x+3,y+7,10,2,ink);
            return;
        } else if(i.kind==='slider' && i.maximum>0) {
            const k=this.atlas.geometry,inset=sliderInset(k,i);
            const left=i.x+inset,right=i.x+i.w-inset,mid=i.y+i.h/2,h=i.style==='component-slider'?6:2;
            const thumb=k.thumb(Number(this.model.drafts?.get?.(i.id)??i.value)||0,left,right,!!i.rtl,i.maximum);
            const filled=i.rtl?right-thumb:thumb-left;
            const base=i.style==='base', radius=base?0:h/2, half=base?7:8;
            if(inset) {
                const thickness=Math.min(3,inset),ink=rgba(i.enabled===false?'#828882':i.ink||'#828882');
                this.quad(left,mid-thickness/2,right-left,thickness,rgba('#b2b9b2'),undefined,thickness/2);
                this.quad(i.rtl?thumb:left,mid-thickness/2,filled,thickness,ink,undefined,thickness/2);
                this.quad(thumb-inset,mid-inset,2*inset,2*inset,ink,undefined,inset);
                return;
            }
            this.quad(i.x,mid-h/2,i.w,h,rgba('#d4d4d4'),undefined,radius);
            this.quad(i.rtl?thumb:i.x,mid-h/2,filled,h,rgba('#171717'),undefined,radius);
            this.quad(thumb-half,mid-half,half*2,half*2,rgba('#ffffff'),rgba(base?'#171717':'#737373'),base?0:8,1);
            return;
        } else if(editable(i)&&!i.otpCells) {this.field(i);return;}
        for(const line of i.lines||[]) this.text(i,line.text,line.x,line.baseline,line.width??-1);
    }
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
    context.configure({device,format,alphaMode:'premultiplied'});
    const over={operation:'add',srcFactor:'one',dstFactor:'one-minus-src-alpha'};
    const pipeline=await device.createRenderPipelineAsync({label:'Goobase atlas',layout:'auto',
        vertex:{module:vert,entryPoint:'vertexMain'},fragment:{module:frag,entryPoint:'fragmentMain',
            targets:[{format,blend:{color:over,alpha:over}}]}});
    device.addEventListener('uncapturederror',event=>{
        canvas.dispatchEvent(new CustomEvent('goobase-device-lost',{detail:event.error}));
    });
    const uniform=device.createBuffer({size:16,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST});
    const sampler=device.createSampler({minFilter:'linear',magFilter:'linear'});
    let storage=null, storageSize=0, bindingAtlas=null;
    let modelPipeline, depth;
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
        device.queue.writeBuffer(uniform,0,new Float32Array([2/width,2/height,0,0]));
        if(frame.count) device.queue.writeBuffer(storage,0,frame.memory,0,frame.count*80);
        const encoder=device.createCommandEncoder();
        const [r,g,b,a]=clear;
        const view=context.getCurrentTexture().createView();
        const color={view,loadOp:'load',storeOp:'store'};
        let pass=encoder.beginRenderPass({colorAttachments:[{...color,clearValue:{r,g,b,a},loadOp:'clear'}]});
        let slot=0;
        pass.setPipeline(pipeline);
        for(const run of frame.runs) {
            const c=run.clip, fx=pw/width, fy=ph/height;
            const x=Math.max(0,Math.round(c.x*fx)),y=Math.max(0,Math.round(c.y*fy));
            const right=Math.min(pw,Math.round((c.x+c.w)*fx)),bottom=Math.min(ph,Math.round((c.y+c.h)*fy));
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
            const image=run.image||blank;
            if(!groups.has(image)) {
                const resources=[{buffer:uniform},{buffer:storage},atlas.view,sampler,image.view,sampler];
                groups.set(image,device.createBindGroup({layout:pipeline.getBindGroupLayout(0),
                    entries:resources.map((resource,binding)=>({binding,resource}))}));
            }
            pass.setScissorRect(x,y,right-x,bottom-y);
            pass.setBindGroup(0,groups.get(image));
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
        destroy() { device.destroy(); }
    };
}

export async function createPainter(canvas, preference='auto') {
    await loadFonts();
    if (!['auto','webgpu','webgl2'].includes(preference)) throw Error('Unknown renderer: '+preference);
    let device;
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
    const glyphs=new GlyphAtlas(device);
    let scene=null, model={}, destroyed=false, redraw=0;
    let rendered=null, memory=new ArrayBuffer(1024*80);
    const epochs=new Map(),fields=new Map();
    function schedule() {
        if(!redraw && !destroyed) redraw=requestAnimationFrame(()=>{redraw=0; if(scene) render();});
    }
    const images=new Images(device,schedule);
    window.addEventListener('online',schedule);

    function render() {
        if(destroyed) return;
        const width=canvas.clientWidth,height=canvas.clientHeight;
        if (!width||!height) return;
        const density=Math.min(devicePixelRatio||1,device.maxDimension/Math.max(width,height));
        const pw=Math.max(1,Math.round(width*density)), ph=Math.max(1,Math.round(height*density));
        if(canvas.width!==pw||canvas.height!==ph) {canvas.width=pw;canvas.height=ph;}
        const prepare=()=>{
            const frame=new Frame(glyphs,images,{x:0,y:0,w:width,h:height},density,pw,ph,model,memory,epochs,fields);
            for(const item of scene.items||[]) frame.item(item);
            return frame;
        };
        let frame;
        try {frame=prepare();} catch(error) {
            if(!(error instanceof AtlasFull)) throw error;
            // Repack the current viewport. Previous submissions own their previous texture.
            glyphs.reset();frame=prepare();
        }
        memory=frame.memory;
        device.submit(frame,width,height,pw,ph,rgba(scene.background||'#ffffff'),glyphs.texture,images.blank);
        rendered=frame.stops;
        if(frame.animated) schedule();
    }
    return {
        canvas,
        draw(next,state,geometry) {
            glyphs.geometry=geometry;
            if(scene?.page!==next.page) {epochs.clear();fields.clear();}
            scene=next;model=state;render();
        },
        scrollField(id,rows) {
            return fields.get(id)?.scroll(rows) || false;
        },
        moveCaret(id,text,caret,upstream,key,column) {
            let field=fields.get(id);
            if (!field) return undefined;
            // A key can arrive before the previous edit has reached its first paint.
            if (field.value!==text) {
                const next=new FieldLayout(text,field.font,field.density,field.width,field.spacing,glyphs);
                next.first=field.first;
                next.capacity=field.capacity;
                fields.set(id,next);
                field=next;
            }
            return field.move(caret,upstream,key,column);
        },
        caretHit(id,x,y,bounds) {
            const lines=rendered?.get(id);
            if(!lines?.length) return undefined;
            const edge=(line,last)=>({index:line.stops[last?line.stops.length-1:0][1],upstream:!!(last && line.softEnd)});
            const field=fields.get(id);
            if (y<bounds.y) return field?{index:field.row(field.first).start,upstream:false}:edge(lines[0],false);
            if (y>=bounds.y+bounds.h) {
                const last=field && (field.row(field.first+field.capacity-1) || field.rows.at(-1));
                return last?{index:last.end,upstream:last.softEnd}:edge(lines.at(-1),true);
            }
            let best=lines[0],distance=Infinity;
            for (const ln of lines) {
                const dy=Math.max(0,ln.top-y,y-ln.bottom);
                if(dy<distance) {distance=dy;best=ln;}
            }
            const stops=best.stops;
            let lo=0,hi=stops.length-1;
            while (lo<hi) {
                const mid=(lo+hi)>>>1;
                if (glyphs.geometry.before(x,stops[mid][0],stops[mid+1][0])) hi=mid;
                else lo=mid+1;
            }
            return {index:stops[lo][1],upstream:!!(best.softEnd && lo===stops.length-1)};
        },
        destroy() {
            destroyed=true;
            window.removeEventListener('online',schedule);
            cancelAnimationFrame(redraw);
            device.destroy();
        }
    };
}

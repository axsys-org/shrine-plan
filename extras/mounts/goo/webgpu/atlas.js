import {openFontEngine,faces} from './wasm/text-api.mjs';
export const slug=new URLSearchParams(location.search).get('text')!=='bitmap';
export const PAGE = 1024;
export async function openText(device) {
    let texture,layers=1,published=0;
    const api=await openFontEngine({
        upload(ptr,x,y,page,w,h) {
            if(page>=layers) {
                const old=texture;
                texture=device.createGlyphTexture(layers*2,old,layers);
                layers*=2;
                device.destroyTexture(old);
            }
            device.writeGlyph(texture,x,y,page,w,h,new Uint8Array(api.memory.buffer,ptr,w*h));
        }
    });
    await Promise.all(faces.map(async (name,id)=>{
        const response=await fetch('./font/'+name+'.ttf');
        if(!response.ok) throw Error('Missing font '+name);
        const bytes=new Uint8Array(await response.arrayBuffer());
        const ptr=api.fontData(bytes.length);
        new Uint8Array(api.memory.buffer,ptr,bytes.length).set(bytes);
        if(!api.loadFace(id,bytes.length)) throw Error('Invalid font '+name);
    }));
    texture=device.createGlyphTexture(1,null,0);
    const fields=new Map();
    function store(text) {
        const p=api.reserve(text.length),units=new Uint16Array(api.memory.buffer,p,text.length);
        for(let i=0;i<text.length;i++) units[i]=text.charCodeAt(i);
        return text.length;
    }
    function stop(ptr) {
        if(!ptr) return;
        const [index,upstream]=new Int32Array(api.memory.buffer,ptr,2);
        const column=new Float32Array(api.memory.buffer,ptr+8,1)[0];
        return {index,upstream:!!upstream,column:column<0?undefined:column};
    }
    return {api,store,get texture(){return texture;},
        publish() {
            const end=api.pathCount();
            while(published<end) {
                const x=published%1024,y=published>>10;
                const w=Math.min(1024-x,end-published),h=x?1:Math.floor((end-published)/w);
                const offset=api.paths()+16*published;
                device.writePaths(x,y,w,h,new Uint32Array(api.memory.buffer,offset,w*h*4));
                published+=w*h;
            }
        },
        field(id) {
            if(!fields.has(id)) fields.set(id,api.field());
            return fields.get(id);
        },
        clear() {for(const field of fields.values()) api.drop(field);fields.clear();},
        reset(next=device) {
            if (device===next) device.destroyTexture(texture);
            else {device=next;published=0;}
            api.reset();layers=1;texture=device.createGlyphTexture(1,null,0);
        },
        scrollField(id,rows) {return fields.has(id) && api.scroll(fields.get(id),rows);},
        formatEdit(text,caret,pattern,fraction,cells) {
            if(text.length>65536 || pattern.length>128) return;
            store(text+pattern);
            const n=api.formatEdit(text.length,caret,pattern.length,fraction,cells);
            if(n<0) return;
            const units=new Uint16Array(api.memory.buffer,api.reserve(0),n+2);
            let value='';
            for(let i=2;i<units.length;i+=4096)
                value+=String.fromCharCode(...units.subarray(i,i+4096));
            return {value,caret:units[0]+65536*units[1]};
        },
        moveCaret(id,text,caret,upstream,key,column) {
            if(fields.has(id)) return stop(api.move(fields.get(id),store(text),caret,upstream,key,column??-1));
        },
        caretHit(id,x,y,{y:top,h}) {
            if(fields.has(id)) return stop(api.hit(fields.get(id),x,y,top,top+h));
        }
    };
}

const encodedImages=new Map();
const meshKeys=new Set();
const materialKeys=new Set();
async function imageBytes(key) {
    const response=await fetch('./image/'+encodeURIComponent(key)+'.rgba');
    if (!response.ok) throw Error('Could not load image '+key);
    return response.arrayBuffer();
}
export async function loadGalleryImages() {
    const response=await fetch('./image/catalog.json');
    if (!response.ok) throw Error('Could not load gallery image catalog');
    await Promise.all((await response.json()).map(async key=>{
        if (key.startsWith('pbr-')) {
            materialKeys.add(key);
            return;
        }
        if (/^[a-zA-Z0-9_-]{1,64}\.mesh$/.test(key)) {
            meshKeys.add(key.slice(0,-5));
            return;
        }
        encodedImages.set(key,await imageBytes(key));
    }));
}
export class Images {
    constructor(device, redraw) {
        this.device=device; this.redraw=redraw; this.images=new Map();
        this.meshes=new Map();
        this.blank=device.createImage(1,1,new Uint8Array(4));
    }
    material(key) {
        return materialKeys.has(key)?this.get(key):null;
    }
    mesh(key) {
        if (!meshKeys.has(key)) return null;
        if (!this.meshes.has(key)) {
            if (!navigator.onLine) return null;
            this.meshes.set(key,null);
            this.loadMesh(key).then(mesh=>{this.meshes.set(key,mesh);this.redraw();})
                .catch(error=>console.warn('Goobase model',key,error.message));
        }
        return this.meshes.get(key);
    }
    async loadMesh(key) {
        const response=await fetch('./image/'+key+'.mesh');
        if (!response.ok) throw Error('Could not load mesh '+key);
        const data=await response.arrayBuffer();
        const header=new DataView(data);
        const n=header.getUint32(4,true), count=header.getUint32(8,true);
        if (header.getUint32(0,true)!==0x314d4650 || !n || !count || count%3 ||
            12+32*n+4*count!==data.byteLength) throw Error('Invalid PFM1 dimensions');
        const indices=new Uint32Array(data,12+32*n,count);
        if(indices.some(i=>i>=n)) throw Error('Invalid PFM1 index');
        return this.device.createMesh(new Uint8Array(data,12,32*n),indices);
    }
    get(key) {
        if (!key || !/^[A-Za-z0-9_-]{1,64}$/.test(key)) return null;
        if (!this.images.has(key)) {
            const data=encodedImages.get(key);
            if (data) {
                const image=this.upload(data);
                this.images.set(key,image);
                return image;
            }
            if (!navigator.onLine) return null;
            this.images.set(key,null);
            imageBytes(key).then(bytes=>{
                if (materialKeys.has(key)) {
                    const h=new DataView(bytes);
                    if(h.getUint32(0,true)!==768||h.getUint32(4,true)!==1024) throw Error('Invalid material planes');
                }
                this.images.set(key,this.upload(bytes));this.redraw();
            })
                .catch(error=>console.warn('Goobase image',key,error.message));
        }
        return this.images.get(key);
    }
    upload(bytes) {
        const header=new DataView(bytes);
        const w=header.getUint32(0,true), h=header.getUint32(4,true);
        if (!w||!h||w>2048||h>2048||w*h>1048576||bytes.byteLength!==8+w*h*4) throw Error('Invalid RGBA dimensions');
        return this.device.createImage(w,h,new Uint8Array(bytes,8));
    }
}

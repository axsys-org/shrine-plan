// Both GPU backends consume the same rasterized coverage masks and atlas UVs.
export const PAGE = 1024;
const MAX_LAYERS = 32;
const faces = ['goo-Sans400','goo-Sans520','goo-Sans550','goo-Sans620','goo-Sans650','goo-Sans750',
    'goo-Italic400','goo-italic520','goo-italic550','goo-italic620','goo-italic650','goo-italic750',
    'goo-Mono400','goo-mono700','goo-hebrew'];
const aliases = {'component-Sans400':'goo-Sans400','component-Sans500':'goo-Sans520',
    'component-Sans600':'goo-Sans620','component-Sans700':'goo-Sans750'};
export async function loadFonts() {
    const results = await Promise.allSettled(faces.map(async name => {
        const font = await new FontFace(name, 'url("./font/'+name+'.ttf")').load();
        document.fonts.add(font);
    }));
    if (results[0].status !== 'fulfilled') throw Error('Could not load the Goobase UI font');
}
export function fontSpec(item, density = 1) {
    const name = aliases[item.font] || (faces.includes(item.font) ? item.font : 'goo-Sans400');
    return Math.max(1,(item.size || 14)*density)+'px "'+name+'", "goo-hebrew", sans-serif';
}

export class GlyphAtlas {
    constructor(device) {
        this.device = device;
        this.mask = new OffscreenCanvas(1,1);
        this.ctx = this.mask.getContext('2d',{willReadFrequently:true});
        this.reset();
    }
    reset() {
        if (this.texture) this.device.destroyTexture(this.texture);
        this.texture = null;
        this.layers = 0;
        this.page = this.x = this.y = this.shelfHeight = 0;
        this.glyphs = new Map();
        this.grow(1);
    }
    grow(layers) {
        const old = this.texture;
        this.texture = this.device.createGlyphTexture(layers, old, this.layers);
        if (old) this.device.destroyTexture(old);
        this.layers = layers;
    }
    get(text,font) {
        const key = font+'\n'+text;
        const cached = this.glyphs.get(key);
        if (cached) return cached;
        const c = this.ctx;
        c.font = font;
        c.fontKerning = 'none';
        const metrics = c.measureText(text);
        const glyph = {advance:metrics.width, w:0, h:0};
        if (metrics.actualBoundingBoxRight+metrics.actualBoundingBoxLeft>0 &&
            metrics.actualBoundingBoxAscent+metrics.actualBoundingBoxDescent>0) {
            const left=Math.ceil(metrics.actualBoundingBoxLeft), top=Math.ceil(metrics.actualBoundingBoxAscent);
            const w=left+Math.ceil(metrics.actualBoundingBoxRight)+2, h=top+Math.ceil(metrics.actualBoundingBoxDescent)+2;
            if (w>PAGE || h>PAGE) throw Error('Glyph mask exceeds the glyph atlas page');
            if (this.x+w>PAGE) { this.x=0; this.y+=this.shelfHeight; this.shelfHeight=0; }
            if (this.y+h>PAGE) { this.page++; this.x=this.y=this.shelfHeight=0; }
            if (this.page>=MAX_LAYERS) throw new AtlasFull();
            if (this.page>=this.layers) this.grow(Math.min(MAX_LAYERS,this.layers*2));
            if (this.mask.width<w) this.mask.width=w;
            if (this.mask.height<h) this.mask.height=h;
            c.clearRect(0,0,w,h);
            c.font=font; c.fontKerning='none'; c.fillStyle='white'; c.textAlign='left';
            c.fillText(text,left+1,top+1);
            const rgba=c.getImageData(0,0,w,h).data;
            const alpha=new Uint8Array(w*h);
            for (let i=0;i<alpha.length;i++) alpha[i]=rgba[4*i+3];
            this.device.writeGlyph(this.texture,this.x,this.y,this.page,w,h,alpha);
            Object.assign(glyph,{w,h,dx:-left-1,dy:-top-1,page:this.page,
                uv:[this.x/PAGE,this.y/PAGE,(this.x+w)/PAGE,(this.y+h)/PAGE]});
            this.x+=w; this.shelfHeight=Math.max(this.shelfHeight,h);
        }
        this.glyphs.set(key,glyph);
        return glyph;
    }
}
export class AtlasFull extends Error {}

const encodedImages=new Map();
async function imageBytes(key) {
    const response=await fetch('./image/'+encodeURIComponent(key)+'.rgba');
    if (!response.ok) throw Error('Could not load image '+key);
    return response.arrayBuffer();
}
export async function loadGalleryImages() {
    const response=await fetch('./image/catalog.json');
    if (!response.ok) throw Error('Could not load gallery image catalog');
    await Promise.all((await response.json()).map(async key=>{
        encodedImages.set(key,await imageBytes(key));
    }));
}
export class Images {
    constructor(device, redraw) {
        this.device=device; this.redraw=redraw; this.images=new Map();
        this.blank=device.createImage(1,1,new Uint8Array(4));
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
            this.images.set(key,null);
            imageBytes(key).then(bytes=>{this.images.set(key,this.upload(bytes));this.redraw()})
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

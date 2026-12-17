// Capture the actual compositor output for every route published by this build.
// Run against a local wasm/serve.mjs serving SITE. Never substitute a fixture
// list of pages. A missing or duplicated story must not silently pass.
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {mkdir} from 'node:fs/promises';
import {join} from 'node:path';
import {openGalleryRuntime} from './enki.mjs';
import {galleryFixture} from './gallery-fixture.mjs';

const out=process.env.GOO_SCREENSHOTS;
assert.ok(out,'Set GOO_SCREENSHOTS to a capture directory');
const url=new URL(process.env.GOO_WASM_URL || 'http://127.0.0.1:8767/');
url.searchParams.set('renderer',process.env.GOO_TEST_RENDERER || 'webgl2');
const routes=['catalog'];
const probes=new Map();
const app=await openGalleryRuntime(await galleryFixture());
try {
    const vp={width:1000,height:720};
    let s=app.prepare(vp);
    for (let i=1;;++i) {
        for(const n of s.items) if(n.action && n.id.startsWith('catalog/go/')) routes.push(n.id.slice(11));
        const next='catalog/list/'+i;
        if(!s.items.some(n=>n.action && n.id===next)) break;
        s=app.prepare(vp,'activate',next,next);
    }
    assert.equal(new Set(routes).size,routes.length);
    assert.ok(routes.includes('component/icon') && routes.includes('component/combobox'));
    // Sample high-contrast marks inside their own bounds. The surrounding
    // chrome can look perfectly normal when a path or a font is missing.
    for (const [route,prefix,count] of [
        ['component/icon','component/icon/glyph/2/',7],
        ['component/otp-input','component-otp/single/',6],
    ]) {
        app.prepare(vp,'activate','catalog/go/'+route);
        for(const [width,height] of [[1280,960],[390,844]]) {
            const scene=app.prepare({width,height});
            const boxes=scene.items.filter(n=>n.id.startsWith(prefix) &&
                (n.id.endsWith('/digit') || n.pathIndex)).map(n=>[n.x,n.y,n.w,n.h]);
            assert.equal(boxes.length,count,route+' mark count');
            probes.set(route+width,boxes);
        }
    }
} finally { app.close(); }

const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE || 'playwright');
const browser=await chromium.launch({executablePath:process.env.CHROMIUM || undefined,
    args:process.env.GOO_BROWSER_FLAGS?.split(' ').filter(Boolean) || ['--use-angle=gl']});
try {
    const page=await browser.newPage({viewport:{width:1280,height:960},reducedMotion:'reduce'});
    const errors=[];
    page.on('pageerror',e=>errors.push(e.message));
    page.on('response',r=>{if(r.status()>=400) errors.push(r.status()+' '+r.url());});
    for(const dir of ['desktop','phone']) await mkdir(join(out,dir),{recursive:true});
    for(const route of routes) {
        const name=route.replaceAll('/','--')+'.png';
        url.searchParams.set('page',route==='catalog'?'':route);
        await page.setViewportSize({width:1280,height:960});
        await page.goto(url.href);
        const id=route==='catalog'?route:'catalog/'+route;
        await page.locator('canvas[data-runtime="enki-wasm"][data-page="'+id+'"]').waitFor();
        for(const [dir,width,height] of [['desktop',1280,960],['phone',390,844]]) {
            if(dir==='phone') await page.setViewportSize({width,height});
            await page.waitForFunction(([width,height])=>{
                const c=document.querySelector('canvas');
                return c.width===width && c.height===height;
            },[width,height]);
            await page.evaluate(()=>new Promise(done=>requestAnimationFrame(()=>requestAnimationFrame(()=>done()))));
            const png=await page.screenshot({path:join(out,dir,name)});
            assert.deepEqual(errors,[],route+': '+errors.join(', '));
            assert.ok(png.length>width*height/200,route+' blank '+dir+' screenshot');
            const boxes=probes.get(route+width);
            if(boxes) {
                const missing=await page.evaluate(async ([boxes,data])=>{
                    const img=await createImageBitmap(await (await fetch('data:image/png;base64,'+data)).blob());
                    const ctx=new OffscreenCanvas(img.width,img.height).getContext('2d');
                    ctx.drawImage(img,0,0);
                    return boxes.filter(([x,y,w,h])=>{
                        const pixels=ctx.getImageData(x,y,w,h).data;
                        let ink=0;
                        for(let i=0;i<pixels.length;i+=4) if(pixels[i]<160) ink++;
                        return ink<8;
                    });
                },[boxes,png.toString('base64')]);
                assert.deepEqual(missing,[],route+' missing marks at '+width);
            }
        }
        console.log(route);
    }
} finally { await browser.close(); }

// Use a headless browser and the real gallery. Timings end at canvas submission.
import assert from 'node:assert/strict';
import {launch} from './browser-test.mjs';
const base=process.env.GOO_WASM_URL || 'http://127.0.0.1:8767/';
const samples=Number(process.env.GOO_HOVER_SAMPLES || 40);
const browser=await launch();
const page=await browser.newPage({viewport:{width:1280,height:900},reducedMotion:'reduce'});
try {
    await page.goto(new URL('?renderer=webgl2&page=component/button&inspect=1',base).href);
    const canvas=page.locator('#gallery');
    await canvas.locator('xpath=self::*[@data-page="catalog/component/button"]').waitFor({timeout:60000});
    const targets=await page.evaluate(async()=>{
        const {openFoilScene}=await import('/wasm/browser-scene.mjs');
        const copy=await openFoilScene();
        const scene=copy.dispatch({type:'viewport',width:innerWidth,height:innerHeight});
        return ['Default','Primary'].map(name=>{
            const n=scene.items.find(x=>x.id.endsWith('/variant/'+name) && x.action);
            if (!n) throw Error('Missing '+name);
            return {id:n.id,x:n.x+6,y:n.y+n.h/2};
        });
    });
    await page.evaluate(()=>{
        const canvas=document.querySelector('#gallery');
        const gl=canvas.getContext('webgl2');
        // A changed target can submit inside either handler, before bubbling.
        let input,entry,handler;
        for(const type of ['pointerrawupdate','pointermove']) {
            canvas.addEventListener(type,e=>{input=e;entry=performance.now();handler=undefined;},true);
            canvas.addEventListener(type,()=>{handler=performance.now();});
        }
        window.expectHover=(x,y,pixel)=>{
            window.hoverFrame=new Promise(resolve=>{
                canvas.addEventListener('goobase-frame',()=>{
                    const end=performance.now();
                    const row={source:input.type,frame:end-input.timeStamp,
                        dispatch:entry-input.timeStamp,work:(handler??end)-entry};
                    if(pixel) {
                        const rgba=new Uint8Array(4);
                        gl.readPixels(x,canvas.height-1-Math.floor(y),1,1,gl.RGBA,gl.UNSIGNED_BYTE,rgba);
                        row.rgb=[...rgba].slice(0,3);
                    }
                    resolve(row);
                },{once:true});
            });
        };
    });
    const move=async(target,pixel)=>{
        await page.evaluate(([point,inspect])=>window.expectHover(point.x,point.y,inspect),[target,pixel]);
        await page.mouse.move(target.x,target.y);
        return page.evaluate(()=>window.hoverFrame);
    };
    for(let i=0;i<6;i++) await move(targets[i%2],false);
    const counters=()=>page.evaluate(()=>({...petafab.display,frames:Number(document.querySelector('#gallery').dataset.frames)}));
    const before=await counters();
    const rows=[];
    for(let i=0;i<samples;i++) rows.push(await move(targets[i%2],false));
    const colors=[];
    for(let i=0;i<2;i++) colors.push((await move(targets[i],true)).rgb);
    assert.ok(colors[0].every(v=>v===242),'Default hovered fill: '+colors[0]);
    assert.ok(colors[1].every(v=>v===38),'Primary hovered fill: '+colors[1]);
    const after=await counters();
    assert.equal(after.frames-before.frames,samples+2,'Expected one submission per changed target');
    assert.equal(after.builds,before.builds,'Hover rebuilt the display list');
    assert.ok(after.reused>before.reused,'Hover did not reuse any text');
    const percentile=(key,q)=>rows.map(r=>r[key]).sort((a,b)=>a-b)[Math.ceil(q*rows.length)-1];
    const display={builds:after.builds-before.builds,labels:after.labels-before.labels,reused:after.reused-before.reused};
    const raw=rows.filter(r=>r.source==='pointerrawupdate').length;
    console.log(JSON.stringify({samples,raw,preSubmitMs:{p50:percentile('frame',.5),p95:percentile('frame',.95)},dispatchWaitMs:{p50:percentile('dispatch',.5),p95:percentile('dispatch',.95)},handlerMs:{p50:percentile('work',.5),p95:percentile('work',.95)},colors,display}));
} finally {await browser.close();}

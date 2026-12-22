// Exercise the same static counter package on every selected engine.
import assert from 'node:assert/strict';
import {resolve} from 'node:path';
import {launch} from '../goo/wasm/browser-test.mjs';
import {run} from '../petafab-live/test-process.mjs';

async function exercise(browser,engine,url,touch) {
    const viewport=touch?{width:390,height:844}:{width:1440,height:900};
    const page=await browser.newPage({viewport,hasTouch:touch,deviceScaleFactor:touch?2:1,
        isMobile:touch && engine!=='firefox'});
    page.setDefaultTimeout(8000);
    const errors=[];
    page.on('pageerror',e=>errors.push(e.message));
    await page.goto(url+'?inspect=1');
    await page.waitForFunction(()=>window.petafab?.describe().controls[0]);
    const control=()=>page.evaluate(()=>petafab.describe().controls[0]);
    const check=async n=>{
        const label='Add one, count '+n;
        await page.waitForFunction(label=>document.getElementById('add')?.getAttribute('aria-label')===label,label);
        assert.equal((await control()).label,label);
    };
    await check(0);
    const {bounds,actions}=await control();
    const x=bounds.x+32,y=bounds.y+24;
    await page.mouse.move(x,y);
    await page.mouse.down();
    await page.mouse.move(10,10);
    await page.mouse.up();
    await check(0);
    if(touch) await page.touchscreen.tap(x,y);
    else await page.mouse.click(x,y);
    await check(1);
    await page.keyboard.press('Enter');
    await check(2);
    await page.setViewportSize({width:viewport.height,height:viewport.width});
    await page.waitForFunction(w=>{
        const b=petafab.describe().controls[0].bounds;
        return b.x+b.w/2===w/2;
    },viewport.height);
    await check(2);
    assert.equal(await page.evaluate(t=>petafab.invoke(t).status,actions[0].ticket),409);
    assert.ok(await page.evaluate(t=>petafab.invoke(t).ok,(await control()).actions[0].ticket));
    await check(3);
    // The backing canvas can be larger than the viewport. Sample in device pixels.
    await page.waitForFunction(()=>{
        const ctx=document.querySelectorAll('canvas')[1].getContext('2d');
        const {x,y}=petafab.describe().controls[0].bounds;
        const sample=(x,y)=>ctx.getImageData(x*devicePixelRatio,y*devicePixelRatio,1,1).data;
        const button=sample(x+20,y+20),background=sample(1,1);
        return button[3]===255 && button.some((v,i)=>v!==background[i]);
    });
    assert.deepEqual(errors,[]);
    await page.close();
    console.log(engine,browser.version(),touch?'touch 2×':'mouse 1×','input, resize, inspection and paint passed');
}

const server=run(process.execPath,['extras/mounts/goo/wasm/serve.mjs',resolve(process.argv[2]),'0']);
try {
    const [,url]=await server.until(/Serving (http:\/\/\S+)\n/);
    for(const engine of (process.env.PETAFAB_BROWSERS||'chromium').split(',')) {
        const browser=await launch(engine);
        try {
            for(const touch of [false,true]) await exercise(browser,engine,url,touch);
        } finally {await browser.close();}
    }
} finally {await server.stop();}

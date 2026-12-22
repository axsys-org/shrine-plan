// Exercise the real two-pin preview. Inspect the canvases and the public control mirror.
import {createRequire} from 'node:module';
import assert from 'node:assert/strict';
import {join} from 'node:path';
const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE||'playwright');
const browser=await chromium.launch({executablePath:process.env.CHROMIUM});
try {
    const page=await browser.newPage({viewport:{width:1129,height:700}});
    const errors=[];
    page.setDefaultTimeout(8000);
    page.on('pageerror',e=>errors.push(e.message));
    await page.addInitScript(()=>{
        window.paints=0;
        const clear=CanvasRenderingContext2D.prototype.clearRect;
        CanvasRenderingContext2D.prototype.clearRect=function(...args){
            window.paints++;
            return clear.apply(this,args);
        };
    });
    await page.goto(process.env.STUDIO_URL||'http://127.0.0.1:8775/');
    const app=page.frame('app'),perf=page.frame('perf');
    const count=n=>app.waitForFunction(n=>document.getElementById('add')?.ariaLabel==='Add one, count '+n,n);
    const waitForPaint=frame=>frame.waitForFunction(()=>window.paints>0);
    const settle=frame=>frame.evaluate(()=>new Promise(resolve=>
        requestAnimationFrame(()=>requestAnimationFrame(()=>resolve(window.paints)))));
    await count(0);
    await waitForPaint(app);
    await waitForPaint(perf);
    // Hover changes the cursor. A fresh canvas pass would count as a submission.
    const live=await page.evaluate(()=>window.petafab.describe());
    assert.equal(live.entry,'counter/program');
    assert.equal(live.protocol.device.pressure,'nat');
    assert.equal(live.protocol.device.full,'bool');
    const root=await page.evaluate(()=>window.petafab.inspectPin());
    assert.equal(root.hash,live.pin);
    assert.equal(root.arity,9);
    assert.ok(root.parts.length);
    const first=await settle(app);
    await page.mouse.move(400,375);
    assert.equal(await settle(app),first);
    await page.mouse.down();
    await page.mouse.move(20,20);
    await page.mouse.up();
    await count(0);
    await page.mouse.click(400,375);
    await count(1);
    assert.deepEqual(await page.evaluate(t=>window.petafab.invoke(t),live.controls[0].actions[0].ticket),{ok:false,status:409});
    await page.keyboard.press('Enter');
    await count(2);
    await app.locator('#add').evaluate(b=>b.click());
    await count(3);
    // The second paint must come from the live sample feed.
    await perf.waitForFunction(()=>window.paints>=2);
    const steady=await settle(app);
    assert.ok(steady>first);
    if(process.env.GOO_SCREENSHOTS)
        await page.screenshot({path:join(process.env.GOO_SCREENSHOTS,'studio.png')});
    await page.mouse.click(867,455);
    await perf.waitForFunction(()=>document.getElementById('pause').ariaLabel==='Resume');
    const frozen=await settle(perf);
    await page.mouse.click(400,375);
    await count(4);
    const afterClick=await settle(app);
    await page.waitForTimeout(600);
    assert.equal(await settle(perf),frozen);
    assert.equal(await settle(app),afterClick);
    await page.mouse.click(1065,455);
    await perf.waitForFunction(()=>document.getElementById('budget').ariaLabel==='60 Hz');
    await page.keyboard.press('b');
    await perf.waitForFunction(()=>document.getElementById('budget').ariaLabel==='120 Hz');
    await page.keyboard.press('r');
    await page.keyboard.press('Space');
    await perf.waitForFunction(()=>document.getElementById('pause').ariaLabel==='Pause');
    const resumed=await settle(perf);
    await page.mouse.click(400,375);
    await count(5);
    await perf.waitForFunction(n=>window.paints>n,resumed);
    await page.setViewportSize({width:390,height:844});
    await app.waitForFunction(()=>innerWidth===390);
    await count(5);
    await page.setViewportSize({width:1129,height:800});
    await perf.locator('#invoke').waitFor({state:'attached'});
    await page.waitForTimeout(650);
    await page.mouse.click(1065,695);
    await count(6);
    assert.deepEqual(errors,[]);
    console.log('Counter capture, keyboard, activation, vector reuse and live Foil monitor passed');
} finally {await browser.close();}

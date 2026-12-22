import {createRequire} from 'node:module';
import {join} from 'node:path';
import assert from 'node:assert/strict';
const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE||'playwright');

// Optional CPU probe for a whole physical chord. A stage microbenchmark
// cannot see unneeded modifier or key-up dispatches on either side of it.
function observeFrames(){
    window.addEventListener('petafab:boot',({detail})=>{
        window.framesMeasured=[];
        let start,submit,stage=0,events=[];
        detail.observer={
            begin(op){events.push(op);start=performance.now();},
            reply(){stage+=performance.now()-start;},
            submit(){submit=performance.now();},
            submitted(){
                window.framesMeasured.push({stage,events,render:performance.now()-submit});
                stage=0;
                events=[];
            }
        };
    },{once:true});
}
async function measureChords(page){
    await page.keyboard.press('Control+a');
    await page.keyboard.insertText('Hello  مرحبا  こんにちは');
    await page.keyboard.press('Control+Home');
    const frame=()=>page.evaluate(()=>new Promise(resolve=>requestAnimationFrame(()=>resolve(0))));
    await frame();
    await page.evaluate(()=>{window.framesMeasured=[];});
    for(let i=0;i<48;i++){
        await page.keyboard.press(i%2?'Shift+ArrowLeft':'Shift+ArrowRight');
        await frame();
    }
    const frames=await page.evaluate(()=>window.framesMeasured);
    assert.equal(frames.length,48);
    for(const sample of frames) assert.deepEqual(sample.events,['key']);
    const warm=frames.slice(8);
    const p95=key=>Number(warm.map(f=>f[key]).sort((a,b)=>a-b)[Math.ceil(.95*warm.length)-1].toFixed(3));
    console.log(JSON.stringify({chords:warm.length,stageP95ms:p95('stage'),renderP95ms:p95('render')}));
}

const browser=await chromium.launch({executablePath:process.env.CHROMIUM});
try {
    for(const [width,height,mobile] of [[840,680,false],[390,844,true]]) {
        const page=await browser.newPage({viewport:{width,height},isMobile:mobile,hasTouch:mobile});
        const errors=[];
        page.on('pageerror',err=>errors.push(err.message));
        page.setDefaultTimeout(10000);
        const measure=!mobile && process.env.EDITOR_BENCH==='1';
        if(measure) await page.addInitScript(observeFrames);
        const url=new URL(process.env.EDITOR_URL);
        if(!mobile) url.searchParams.set('inspect','1');
        await page.goto(url.href);
        await page.locator('#upper').waitFor({state:'attached'});
        const focus=name=>page.waitForFunction(n=>document.activeElement?.id===n,name);
        const value=(id,text)=>page.waitForFunction(([id,text])=>document.getElementById(id)?.value===text,[id,text]);
        const click=async(x,y)=>mobile?page.touchscreen.tap(x,y):page.mouse.click(x,y);
        await click(width/2+98,193);
        await focus('upper');
        await page.keyboard.press('End');
        await page.keyboard.type('x');
        await value('upper','x'.repeat(21));
        await click(width/2,300);
        await focus('lower');
        if(mobile) {
            assert.equal(await page.evaluate(()=>window.petafab),undefined);
        } else {
            // Let the wrap animation settle before taking a revision-bound ticket.
            await page.waitForTimeout(160);
            const snapshot=await page.evaluate(()=>window.petafab.describe());
            assert.equal(snapshot.focus,'lower');
            await page.keyboard.press('Shift');
            assert.equal(await page.evaluate(()=>window.petafab.describe().revision),snapshot.revision);
            const field=snapshot.controls.find(c=>c.id===snapshot.focus);
            assert.equal(field.value,'answer');
            assert.ok(field.bounds.y>snapshot.controls[0].bounds.y);
            const old=field.actions.find(a=>a.op==='replace').ticket;
            await page.keyboard.press('Control+a');
            const rejected=await page.evaluate(t=>window.petafab.invoke(t,'stale'),old);
            assert.deepEqual(rejected,{ok:false,status:409});
            await value('lower','answer');
            const replaced=await page.evaluate(()=>{
                const s=window.petafab.describe();
                const c=s.controls.find(k=>k.id===s.focus);
                return window.petafab.invoke(c.actions.find(a=>a.op==='replace').ticket,'reviewed');
            });
            assert.ok(replaced.ok);
            await value('lower','reviewed');
            if(measure) await measureChords(page);
        }
        await page.keyboard.press('Control+a');
        const cdp=await page.context().newCDPSession(page);
        await cdp.send('Input.imeSetComposition',{text:'日本',selectionStart:2,selectionEnd:2});
        await page.setViewportSize({width,height:height-240});
        await page.evaluate(()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve()))));
        await focus('lower');
        if(!mobile) assert.ok(await page.evaluate(()=>window.petafab.describe().controls
            .every(c=>!c.actions.some(a=>a.op==='replace'))));
        await cdp.send('Input.insertText',{text:'日本'});
        await value('lower','日本');
        await page.keyboard.insertText('👨‍👩‍👧');
        await page.keyboard.press('Backspace');
        await value('lower','日本');
        if(process.env.GOO_SCREENSHOTS) await page.screenshot({path:join(process.env.GOO_SCREENSHOTS,'editor-'+width+'.png')});
        await page.setViewportSize({width:height,height:width});
        await focus('lower');
        await page.keyboard.insertText('語');
        await value('lower','日本語');
        assert.deepEqual(errors,[]);
        console.log(width,'editor pointer, wrap, IME, grapheme delete and focus after resize passed');
        await page.close();
    }
} finally {await browser.close();}

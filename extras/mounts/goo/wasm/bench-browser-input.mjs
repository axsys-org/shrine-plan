// Time trusted key events through the frame that contains the changed field.
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
const require=createRequire(import.meta.url);
const {chromium}=require(process.env.PLAYWRIGHT_PACKAGE || 'playwright');
const browser=await chromium.launch({executablePath:process.env.CHROMIUM,
    args:process.env.GOO_BROWSER_FLAGS?.split(' ') || ['--use-angle=gl']});
try {
    const base=process.env.GOO_WASM_URL || 'http://127.0.0.1:8767/';
    const context=await browser.newContext({viewport:{width:1000,height:720},reducedMotion:'reduce'});
    for (const route of ['catalog','base/input']) {
        const page=await context.newPage();
        const trace=[];
        page.on('console',message=>{
            if (message.text().startsWith('TRACE ')) trace.push(JSON.parse(message.text().slice(6)));
        });
        const url=new URL(base);
        url.searchParams.set('renderer',process.env.GOO_TEST_RENDERER || 'webgl2');
        url.searchParams.set('page',route);
        // Observe exactly the value consumed by the painter, including local text echo.
        await page.route('**/paint.js',async route=>{
            const response=await route.fetch();
            const src=await response.text(),needle='draw(next,state={}) {';
            assert.ok(src.includes(needle));
            const probe=`const field=next.items.find(n=>n.id===state.focus);
                window.paintedKeyField={rows:next.items.filter(n=>n.id.startsWith('catalog/go/') && n.action).map(n=>n.id),
                    count:next.items.find(n=>n.id==='catalog/count')?.lines[0].text,value:state.drafts?.get(field?.id)??field?.value,
                    settled:!!field && !state.drafts?.has(field.id)};`;
            await route.fulfill({response,body:src.replace(needle,needle+probe)});
        });
        await page.goto(url.href);
        await page.locator('canvas[data-page="'+(route==='catalog'?route:'catalog/'+route)+'"]').waitFor();
        if (route==='catalog') await page.evaluate(async()=>{
            const {openFoilScene}=await import('/wasm/browser-scene.mjs');
            const app=await openFoilScene();
            app.dispatch({type:'viewport',width:innerWidth,height:innerHeight});
            window.expected=new Map();
            for (const value of ['','a']) {
                const scene=app.dispatch({type:'input',id:'catalog/search',value});
                window.expected.set(value,{rows:scene.items.filter(n=>n.action && n.id.startsWith('catalog/go/')).map(n=>n.id),
                    count:scene.items.find(n=>n.id==='catalog/count').lines[0].text});
            }
        });
        const target=route==='catalog'?page.locator('[id="catalog/search"]'):page.locator('button[role="textbox"]:not([id="catalog/search"])').first();
        await target.waitFor({state:'attached'});
        if(route==='catalog') await page.keyboard.press('Control+k');
        else await page.mouse.click(367,155);
        await page.keyboard.press('End');
        await page.waitForFunction(()=>document.activeElement.tagName==='TEXTAREA');
        await page.evaluate(()=>{
            const field=document.activeElement, canvas=document.querySelector('canvas');
            let key,begin,end,first,settled;
            // A synchronous retained projection can submit before input
            // finishes bubbling. Record both milestones in either order.
            function record() {
                if (end===undefined || !settled) return;
                window.keySamples.push({...settled,handler:end-begin,toFrame:first});
                begin=settled=undefined;
            }
            window.keySamples=[];
            field.addEventListener('keydown',e=>{if(e.isTrusted) key=performance.now();},true);
            field.addEventListener('input',()=>{begin=performance.now();end=undefined;first=undefined;},true);
            document.addEventListener('input',()=>{end=performance.now();record();});
            canvas.addEventListener('goobase-frame',()=>{
                const paint=window.paintedKeyField;
                if (begin===undefined || settled || paint?.value!==field.value) return;
                first??=performance.now()-key;
                if (!paint.settled) return;
                const expected=window.expected?.get(field.value);
                const correct=!expected || (expected.count===paint.count && expected.rows.join()===paint.rows.join());
                settled={correct,toSettled:performance.now()-key,value:paint.value};
                record();
            });
        });
        const original=await page.locator('textarea').inputValue();
        const count=Number(process.env.GOO_KEY_SAMPLES || 40);
        for(let i=0;i<count+6;i++) {
            await page.keyboard.press(i%2?'Backspace':'a');
            await page.waitForFunction(n=>window.keySamples.length>=n,i+1,{polling:1});
        }
        const samples=await page.evaluate(()=>window.keySamples.slice(6));
        assert.ok(samples.every((s,i)=>s.correct && s.value===(i%2?original:original+'a')));
        const p95=k=>samples.map(s=>s[k]).sort((a,b)=>a-b)[Math.ceil(samples.length*.95)-1];
        console.log(JSON.stringify({route,count,handlerP95Ms:p95('handler'),keyToSubmittedFrameP95Ms:p95('toFrame'),settledFrameP95Ms:p95('toSettled')}));
        if (trace.length) {
            const measured=trace.slice(-count);
            const p95=key=>measured.map(s=>s[key]||0).sort((a,b)=>a-b)[Math.ceil(measured.length*.95)-1];
            console.log(JSON.stringify(Object.fromEntries(['plan','worker','bridge','transfer','wait','draw','elapsed'].map(k=>[k,p95(k)]))));
        }
        await page.close();
    }
} finally {await browser.close();}

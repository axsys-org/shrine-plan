// Run against bin/petafab-wasm. PLAYWRIGHT_PACKAGE may point at a checkout
// providing Playwright if it isn't installed in the current workspace.
import assert from 'node:assert/strict';
import {mkdir} from 'node:fs/promises';
import {engine,insetPhone,launch} from './browser-test.mjs';
import {resolve} from 'node:path';

const base=process.env.GOO_WASM_URL || 'http://127.0.0.1:8767/';
const output=process.env.GOO_SCREENSHOTS;
const backend=process.env.GOO_TEST_RENDERER || 'webgl2';
if (output) await mkdir(output,{recursive:true});
const browser=await launch();
try {
    for (const [name,width,height,touch,story] of [
        ['desktop',800,600,false,'files'], ['touch',390,844,true,'files'],
        ['layers',800,600,false,'layers'],
    ]) {
        const context=await browser.newContext({viewport:{width,height},hasTouch:touch,
            isMobile:touch && engine!=='firefox',deviceScaleFactor:touch?2:1});
        const page=await context.newPage();
        const requests=[],errors=[];
        page.on('request',r=>requests.push([r.method(),r.url()]));
        page.on('pageerror',e=>errors.push(e.message));
        const url=new URL(base);
        const fallback=name==='layers' && backend==='webgl2';
        if (fallback) await page.addInitScript(()=>{
            Object.defineProperty(navigator,'gpu',{value:{requestAdapter:async()=>null}});
            Object.defineProperty(window,'Worker',{value:undefined});
        });
        url.search=new URLSearchParams({renderer:fallback?'auto':backend,story});
        await page.goto(url.href);
        await page.locator('canvas[data-runtime="enki-wasm"][data-page="component/checkbox"]').waitFor();
        if (fallback) assert.equal(await page.locator('canvas[data-execution="main"]').getAttribute('data-renderer'),'webgl2');
        const choices=page.getByRole('checkbox');
        async function verify(...values) {
            await page.waitForFunction(expected=>JSON.stringify(Array.from(
                document.querySelectorAll('[role=group] [role=checkbox]'),e=>e.getAttribute('aria-checked')))
                ===JSON.stringify(expected),values);
        }
        await verify('mixed','true','false','false');
        const labels=story==='layers'?['All layers','Fill','Stroke','Shadow']:['All files','README.md','Cargo.toml','main.rs'];
        assert.deepEqual(await choices.allTextContents(),labels);
        assert.match(await page.locator('body').ariaSnapshot(),/checkbox .+ \[checked=mixed\]/);
        assert.ok(requests.some(([,u])=>u.endsWith('/wisp.wasm')));
        assert.ok(requests.some(([,u])=>u.endsWith('/gallery.p6')));
        const top=Math.min(64,Math.floor(height*0.07));
        const cardWidth=Math.min(528,width-2*Math.min(32,Math.round(width*0.055)));
        const indicator={x:Math.round((width-cardWidth)/2)+16,y:top+88+14,width:16,height:16};
        const before=await page.screenshot({clip:indicator});
        // The quiet right side crosses every row edge and the card border.
        const rowEnds={x:Math.floor(width/2),y:top+46,width:Math.ceil(cardWidth/2)+2,height:226};
        const rim={x:indicator.x-3,y:indicator.y+3,width:3,height:10};
        const initialEdges=await page.screenshot({clip:rowEnds});
        const initialRim=await page.screenshot({clip:rim});
        async function checkFocus(keyboard) {
            // WebKit may capture the previous front buffer before the RAF
            // scheduled by focusin has reached the compositor.
            await page.evaluate(()=>new Promise(done=>requestAnimationFrame(()=>requestAnimationFrame(done))));
            const edges=await page.screenshot({clip:rowEnds});
            assert.ok(edges.equals(initialEdges),'A focus border appeared outside the checkbox indicator');
            const edge=await page.screenshot({clip:rim});
            assert.equal(!edge.equals(initialRim),keyboard,'Unexpected keyboard ring at the checkbox');
        }
        if (output) await page.screenshot({path:resolve(output,name+'-mixed.png')});
        await context.setOffline(true);
        const count=requests.length;
        async function restoreSurface() {
            // A mobile browser may evict the context on suspend. No network
            // is available to reload the shaders, worker, fonts or session.
            const checked=await page.screenshot();
            await page.evaluate(()=>new Promise((done,reject)=>{
                const canvas=document.querySelector('#gallery');
                const loss=canvas.getContext('webgl2').getExtension('WEBGL_lose_context');
                if(!loss) return reject(Error('Missing WEBGL_lose_context'));
                const timer=setTimeout(()=>reject(Error('WebGL restore timed out')),10000);
                canvas.addEventListener('webglcontextlost',()=>setTimeout(()=>loss.restoreContext(),0),{once:true});
                canvas.addEventListener('webglcontextrestored',()=>{
                    clearTimeout(timer);
                    requestAnimationFrame(()=>requestAnimationFrame(done));
                },{once:true});
                loss.loseContext();
            }));
            assert.ok(checked.equals(await page.screenshot()),'Restored controls or glyphs differ');
        }
        if (!touch) {
            await page.keyboard.press('Tab');
            assert.equal(await choices.first().evaluate(el=>el===document.activeElement),true);
            await checkFocus(true);
            await page.keyboard.down('Space');
            await page.keyboard.down('Space');
            await verify('mixed','true','false','false');
            await page.keyboard.up('Space');
            await verify('true','true','true','true');
            await page.keyboard.down('Space');
            await page.keyboard.press('Tab');
            await page.keyboard.up('Space');
            await verify('true','true','true','true');
            await page.keyboard.press('Shift+Tab');
            await page.keyboard.press('Space');
            await verify('false','false','false','false');
            await page.keyboard.press('Tab');
            await page.keyboard.press('Space');
            await verify('mixed','true','false','false');
        }
        const x=width/2, y=top+88+22;
        const click=(x,y)=>touch?page.touchscreen.tap(x,y):page.mouse.click(x,y);
        if (touch) await click(x,y);
        else {
            await page.mouse.move(x,y);
            await page.mouse.down();
            await page.evaluate(()=>window.dispatchEvent(new Event('blur')));
            await page.mouse.up();
            await verify('mixed','true','false','false');
            await page.mouse.down();
            await page.locator('canvas').dispatchEvent('pointerup',{pointerId:99,button:0,clientX:x,clientY:y});
            await checkFocus(false);
            await page.mouse.up();
        }
        await verify('true','true','true','true');
        await checkFocus(false);
        assert.notDeepEqual(before,await page.screenshot({clip:indicator}));
        if(name==='desktop' && backend==='webgl2') await restoreSurface();
        await click(x,y+44);
        await verify('mixed','false','true','true');
        await page.keyboard.press('Shift+Tab');
        await page.keyboard.press('Space');
        await verify('true','true','true','true');
        await page.keyboard.press('Space');
        await verify('false','false','false','false');
        await page.keyboard.press('Tab');
        await page.keyboard.press('Space');
        await verify('mixed','true','false','false');
        if (output) await page.screenshot({path:resolve(output,name+'-keyboard.png')});
        if (touch) {
            const box=await insetPhone(page);
            assert.equal(box.x,28);
            assert.equal(box.y,44);
            assert.ok(Math.abs(box.width-358)<1 && Math.abs(box.height-780)<1);
            await click(box.x+box.width/2,box.y+Math.floor(box.height*.07)+110);
            await verify('true','true','true','true');
        }
        if (!touch) {
            async function resize(width,height) {
                const frame=await page.locator('canvas').getAttribute('data-frames');
                await page.setViewportSize({width,height});
                await page.waitForFunction(({width,frame})=>{
                    const canvas=document.querySelector('#gallery');
                    return canvas.width===width*devicePixelRatio && +canvas.dataset.frames>+frame;
                },{width,frame});
            }
            await resize(320,520);
            await verify('mixed','true','false','false');
            // This point is on the newly placed row, to the left of the old card.
            await click(64,146);
            await verify('true','true','true','true');
            await resize(width,height);
            await verify('true','true','true','true');
            await click(x,y+44);
            await verify('mixed','false','true','true');
        }
        assert.deepEqual(requests.slice(count),[]);
        assert.ok(requests.every(([method,url])=>method==='GET' && !url.includes('/session')));
        assert.deepEqual(errors,[]);
        console.log(name+': pointer, keyboard, rendered mark and offline Foil transitions passed');
        await context.close();
    }
    // Drive real text events through the same Foil program as the SDL test.
    {
        const page=await browser.newPage({viewport:{width:1100,height:2550}});
        const text=page.locator('textarea');
        const go=async story=>{
            const url=new URL(base);
            url.search=new URLSearchParams({renderer:backend,page:'component/'+story});
            await page.goto(url.href);
            await page.locator('canvas[data-page="catalog/component/'+story+'"]').waitFor();
        };
        const field=async id=>{
            await page.locator('[id="'+id+'"]').focus();
            await page.waitForFunction(()=>document.activeElement===document.querySelector('textarea'));
        };
        const check=async (value,caret)=>{
            assert.deepEqual(await text.evaluate(t=>[t.value,t.selectionStart,t.selectionEnd]),[value,caret,caret]);
        };
        await go('input');
        await field('component-field/input/phone');
        await page.keyboard.insertText('1234567890');
        await check('(123)-456-7890',14);
        await text.evaluate(t=>t.setSelectionRange(6,9));
        await page.keyboard.insertText('987');
        await check('(123)-987-7890',9);
        await page.keyboard.insertText('z');
        await check('(123)-987-7890',9);
        await field('component-field/input/currency');
        await page.keyboard.insertText('−１２３４５。６７８９');
        await check('-12,345.678',11);
        await text.evaluate(t=>t.setSelectionRange(2,2));
        await page.keyboard.insertText('0');
        await check('-102,345.678',3);
        await go('otp-input');
        await field('component-otp/default');
        await page.keyboard.insertText('a０12');
        await page.keyboard.insertText('3 4567');
        await check('012345',6);
        await page.keyboard.press('ArrowLeft');
        await check('012345',6);
        await page.keyboard.press('Backspace');
        await check('01234',5);
        await field('component-otp/custom');
        await page.keyboard.insertText('7');
        await check('654321',6);
        await page.keyboard.press('Backspace');
        await check('65432',5);
        await page.close();
        console.log('Masked edits, numeric grouping, OTP and caret offsets passed');
    }
    const context=await browser.newContext({viewport:{width:800,height:600}});
    const page=await context.newPage();
    const errors=[], requests=[];
    page.on('pageerror',error=>errors.push(error.message));
    page.on('request',r=>requests.push(r.url()));
    await page.goto(new URL('?renderer='+backend,base).href);
    const at=slug=>page.locator('canvas[data-page="'+slug+'"]').waitFor();
    await at('catalog');
    const nav=page.locator('button[id^="catalog/go/"]');
    const ids=[];
    const activate=async id=>{
        const el=page.locator('[id="'+id+'"]');
        await el.focus();
        await page.keyboard.press('Enter');
    };
    await context.setOffline(true);
    const count=requests.length;
    async function goList(n) {
        await activate('catalog/list/'+n);
        await page.waitForFunction(n=>!document.getElementById('catalog/list/'+n),n);
    }
    let list=0;
    while(true) {
        ids.push(...await nav.evaluateAll(nodes=>nodes.map(n=>n.id)));
        if (!await page.locator('[id="catalog/list/'+(list+1)+'"]').count()) break;
        await goList(++list);
    }
    assert.equal(new Set(ids).size,ids.length);
    assert.ok(ids.length>11);
    const search=async query=>{
        const field=page.locator('[id="catalog/search"]');
        await field.focus();
        const editor=page.locator('textarea');
        await editor.fill(query);
        await page.waitForFunction(q=>document.querySelector('textarea').value===q,query);
    };
    await search('does not exist');
    await page.waitForFunction(()=>document.querySelectorAll('button[id^="catalog/go/"]').length===0);
    await search('');
    await page.locator('[id="'+ids[0].replaceAll('"','\\"')+'"]').waitFor({state:'attached'});
    await page.mouse.click(320,100);
    await at(ids[0].replace('catalog/go/','catalog/'));
    await activate('catalog/back');
    await at('catalog');
    for (const id of ids) {
        await search(id.slice('catalog/go/'.length));
        await activate(id);
        await at(id.replace('catalog/go/','catalog/'));
        if (id==='catalog/go/live-region') {
            await activate('live/save');
            await page.waitForFunction(()=>document.querySelector('[aria-live="polite"]').textContent==='Saved 1 time');
            await activate('live/fail');
            await page.waitForFunction(()=>document.querySelector('[aria-live="assertive"]').textContent.includes('disk full'));
        }
        if (id==='catalog/go/base/radio-group') {
            const radios=page.getByRole('radio');
            const stops=()=>radios.evaluateAll(nodes=>nodes.map(node=>node.tabIndex));
            assert.deepEqual(await stops(),[0,-1,-1]);
            // Click the Express subtitle, whose binding belongs to the radio above it.
            await page.mouse.click(306,192);
            await page.waitForFunction(()=>document.activeElement?.getAttribute('role')==='radio' && document.activeElement.textContent==='Express');
            assert.equal(await radios.nth(1).getAttribute('aria-checked'),'true');
            assert.deepEqual(await stops(),[-1,0,-1]);
            await page.keyboard.press('ArrowUp');
            await page.waitForFunction(()=>document.querySelector('[role=radio]').getAttribute('aria-checked')==='true');
            assert.deepEqual(await stops(),[0,-1,-1]);
        }
        if (!await page.locator('[id="catalog/back"]').count()) {
            await page.keyboard.press('Escape');
            await page.locator('[id="catalog/back"]').waitFor({state:'attached',timeout:4000}).catch(async error=>{throw Error('Unable to dismiss '+id+' ('+await page.locator('body').ariaSnapshot()+')',{cause:error});});
        }
        await activate('catalog/back');
        await at('catalog');
    }
    await search('live-region');
    await activate('catalog/go/live-region');
    await activate('live/save');
    await page.waitForFunction(()=>document.querySelector('[aria-live="polite"]').textContent==='Saved 2 times');
    assert.deepEqual(errors,[]);
    assert.equal(requests.length,count);
    await context.close();
    console.log('Foil catalog: '+ids.length+' stories, search, pointer navigation, keyboard, retained state and announcements passed offline');
} finally {await browser.close();}

import assert from 'node:assert/strict';
import {engine,insetPhone,launch} from './browser-test.mjs';
import {mkdir} from 'node:fs/promises';
import {join} from 'node:path';
const base=process.env.GOO_WASM_URL || 'http://127.0.0.1:8767/';
const out=process.env.GOO_SCREENSHOTS;
const browser=await launch();
try {
    if (out) await mkdir(out,{recursive:true});
    for (const [name,width,height,touch] of [['desktop',1280,900,false],['phone',390,844,true]]) {
        const context=await browser.newContext({viewport:{width,height},hasTouch:touch,deviceScaleFactor:1,reducedMotion:'reduce'});
        const page=await context.newPage();
        const errors=[];
        page.on('pageerror',e=>errors.push(e.message));
        const url=new URL(base);
        if (process.env.GOO_TEST_RENDERER) url.searchParams.set('renderer',process.env.GOO_TEST_RENDERER);
        await page.goto(url.href);
        await page.locator('canvas[data-page="catalog"]').waitFor();
        if (!touch) await page.evaluate(async()=>{
            const url=location.href;
            const {openGallery}=await import('/wasm/browser-scene.mjs');
            history.replaceState({},'','?page=component/button');
            const app=await openGallery();
            try {
                const first=await app.dispatch({type:'viewport',width:974,height:550});
                const ticket=(await app.describe()).controls.flatMap(c=>c.actions)[0].ticket;
                const id=first.scrollPanes.find(p=>p.maxOffset && p.id===app.geometry.body).id;
                const next=await app.dispatch({type:'scroll',id,offset:1});
                if (app.execution!=='worker' || !first.display || next.display!==first.display ||
                    next.scrollPanes.find(p=>p.id===id).offset!==1) throw Error('Lost retained scroll');
                if ((await app.invoke(ticket)).ok) throw Error('Accepted pre-scroll ticket');
                const resized=await app.dispatch({type:'viewport',width:390,height:550});
                if (resized.display===next.display) throw Error('Stale display after resize');
            } finally {app.close();history.replaceState({},'',url);}
        });
        await context.setOffline(true);
        const id=value=>page.locator('[id="'+value+'"]');
        const activate=async value=>{await id(value).focus();await page.keyboard.press('Enter');};
        const nav=page.locator('button[id^="catalog/go/"]');
        const ids=()=>nav.evaluateAll(els=>els.map(el=>el.id));
        const start=await ids();
        // A submitted GPU frame can still present a flat, empty surface.
        // Check the browser compositor's screenshot, not the canvas metadata.
        const shot=await page.screenshot(out?{path:join(out,name+'.png')}:{});
        const visible=await page.evaluate(async data=>{
            const response=await fetch('data:image/png;base64,'+data);
            const img=await createImageBitmap(await response.blob());
            const ctx=new OffscreenCanvas(img.width,img.height).getContext('2d');
            ctx.drawImage(img,0,0);
            const pixels=ctx.getImageData(0,0,img.width,img.height).data;
            let light=0,dark=0;
            for(let i=0;i<pixels.length;i+=4) {
                if (pixels[i]>220) light++;
                if (pixels[i]<140) dark++;
            }
            return light>img.width*img.height/2 && dark>400;
        },shot.toString('base64'));
        assert.ok(visible,name+' catalog pixels missing on first frame');
        // Playwright exposes multi-event touches through Chromium's CDP only.
        const swipe=touch && engine==='chromium';
        if (swipe) {
            const cdp=await context.newCDPSession(page);
            const dispatch=(type,y)=>cdp.send('Input.dispatchTouchEvent',{type,touchPoints:y==null?[]:[{x:180,y}]});
            await dispatch('touchStart',688);
            for(const y of [662,626,590,550,520]) await dispatch('touchMove',y);
            await dispatch('touchEnd');
        } else {
            await page.mouse.move(touch?180:560,360);
            await page.mouse.wheel(0,252);
        }
        // Each row is 56px high. Wait for the last submitted scroll offset so
        // the Back test samples the position after every touch move was applied.
        const finalRow=swipe?3:4, columns=touch?1:2;
        const expectedFirst=start[finalRow*columns];
        assert.ok(expectedFirst);
        await page.waitForFunction(first=>document.querySelector('button[id^="catalog/go/"]')?.id===first,expectedFirst);
        const scrolled=await ids();
        await activate(scrolled[2]);
        await page.locator('canvas[data-page="'+scrolled[2].replace('catalog/go/','catalog/')+'"]').waitFor();
        await activate('catalog/back');
        await page.locator('canvas[data-page="catalog"]').waitFor();
        assert.deepEqual(await ids(),scrolled);
        // Newly visible rows precede the retained rows on a reverse scroll.
        // The ordering of the keyboard controls must match the visual order.
        await page.mouse.move(touch?180:560,360);
        await page.mouse.wheel(0,-300);
        await page.waitForFunction(first=>document.querySelector('button[id^="catalog/go/"]')?.id===first,start[0]);
        assert.deepEqual(await ids(),start);
        if(touch) await activate('catalog/topics');
        await activate('catalog/family/Overlays');
        await id('catalog/go/component/dialog').waitFor({state:'attached'});
        assert.ok(!(await ids()).includes('catalog/go/base/table'));
        await activate('catalog/go/component/dialog');
        // Replay a Tab immediately after focus, before the dialog's first paint.
        await page.evaluate(()=>{
            const field=document.querySelector('textarea');
            field.addEventListener('focus',()=>queueMicrotask(()=>{
                field.dispatchEvent(new KeyboardEvent('keydown',{key:'Tab',code:'Tab',bubbles:true,cancelable:true}));
                field.dataset.firstTab=document.activeElement.id;
            }),{once:true});
        });
        await activate('component/dialog/open/basic');
        await page.waitForFunction(()=>document.querySelector('textarea').hasAttribute('data-first-tab'));
        assert.equal(await page.locator('textarea').getAttribute('data-first-tab'),'component/dialog/select');
        for(let i=0;i<10;i++){
            await page.keyboard.press(i<6?'Tab':'Shift+Tab');
            assert.ok(await page.evaluate(()=>document.activeElement.tagName==='TEXTAREA' ||
                document.activeElement.id.startsWith('component/dialog/')),'Focus escaped Dialog');
        }
        await page.keyboard.press('Escape');
        await page.waitForFunction(()=>document.activeElement?.id==='component/dialog/open/basic');
        await page.keyboard.press('Control+k');
        await page.locator('canvas[data-page="catalog"]').waitFor();
        await page.waitForFunction(()=>document.activeElement?.tagName==='TEXTAREA');
        await activate('catalog/family/all');
        await page.keyboard.press('Control+k');
        await page.locator('textarea').fill('component/avatar');
        await id('catalog/go/component/avatar').waitFor({state:'attached'});
        await page.keyboard.press('Enter');
        await page.locator('canvas[data-page="catalog/component/avatar"]').waitFor();
        if(out) await page.screenshot({path:join(out,name+'-avatar.png')});
        await page.keyboard.press('Control+k');
        await page.locator('canvas[data-page="catalog"]').waitFor();
        await page.waitForFunction(()=>document.activeElement?.tagName==='TEXTAREA');
        await page.locator('textarea').fill('all files');
        await id('catalog/go/files').waitFor({state:'attached'});
        await page.keyboard.press('Enter');
        const files=page.locator('canvas[data-page="catalog/files"]');
        const all='component-choice/checkbox/all-files';
        await files.waitFor();
        await activate('catalog/inspect');
        await activate('pick/source/'+all+'/mark');
        await activate('catalog/paint/prev');
        await activate('catalog/paint/color/#5856d6');
        await activate('catalog/paint/apply');
        await files.waitFor();
        assert.equal(await id(all).getAttribute('aria-checked'),'mixed');
        await activate('catalog/inspect');
        await id('catalog/paint/hex').focus();
        await page.waitForFunction(()=>document.activeElement?.value==='#5856d6');
        await activate('catalog/paint/reset');
        await files.waitFor();
        if (touch) {
            await activate('catalog/back');
            const box=await insetPhone(page);
            await page.touchscreen.tap(box.x+160,box.y+70);
            await page.waitForFunction(()=>document.activeElement?.tagName==='TEXTAREA');
            const input=await page.locator('textarea').boundingBox();
            assert.ok(input.x>=box.x+16 && input.y>=box.y+54 && input.y<box.y+88,'IME anchor outside search field');
        }
        assert.deepEqual(errors,[]);
        await context.close();
        console.log(name+' real scroll, Back, category, modal Tab/Escape, search shortcut, and Return passed offline');
    }
} finally {await browser.close();}

// Run with the built site on localhost. PLAYWRIGHT_PACKAGE may point to a shared installation.
import {createRequire} from 'node:module';
import assert from 'node:assert/strict';
const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE||'playwright');
const browser=await chromium.launch({executablePath:process.env.CHROMIUM,args:['--use-angle=gl']});
const url=process.env.PELAGIC_URL||'http://127.0.0.1:8770/';
try {
    for(const [width,height,mobile] of [[1366,768,false],[390,844,true]]){
        const page=await browser.newPage({viewport:{width,height},hasTouch:mobile,
            isMobile:mobile,reducedMotion:mobile?'reduce':'no-preference'});
        page.setDefaultTimeout(6000);
        const errors=[];
        page.on('pageerror',error=>errors.push(error.message));
        page.on('console',msg=>{if(msg.type()==='error') errors.push(msg.text());});
        await page.addInitScript(()=>{
            addEventListener('petafab:boot',({detail})=>{
                detail.observer={reply(op,packet,state,plates) {
                    window.plates=plates;
                    window.frameState=state;
                }};
            });
            for(const fn of ['fillText','strokeText','measureText']) {
                CanvasRenderingContext2D.prototype[fn]=()=>{throw Error('Unexpected browser typography '+fn)};
            }
        });
        await page.goto(url);
        await page.waitForFunction(()=>window.frameState?.controls);
        assert.ok(await page.evaluate(()=>!!document.querySelector('canvas').getContext('webgl2')));
        assert.equal(await page.locator('body').innerText(),'');
        const validate=async()=>page.evaluate(()=>{
            const groups=[...window.plates.flat(),...window.frameState.items];
            const runs=groups.filter(n=>n.kind==='instances');
            return runs.length>10 && runs.every(n=>n.indices.length===n.label.length &&
                n.offsets.length===n.indices.length+1 && n.offsets[0]===0 &&
                n.offsets.every((a,i)=>!i || a>n.offsets[i-1]) &&
                n.indices.every(i=>i>=0 && i<380) && n.x+n.w<=innerWidth+1 && n.y<innerHeight);
        });
        assert.ok(await validate(),'Positioned glyph runs');
        await page.context().setOffline(true);
        const control=id=>page.evaluate(id=>frameState.controls.find(k=>k.id===id),id);
        const click=async id=>{
            const k=await control(id);
            assert.ok(k,'Missing control '+id);
            const point=[k.x+k.w/2,k.y+k.h/2];
            if(mobile) await page.touchscreen.tap(...point);
            else await page.mouse.click(...point);
        };
        const at=tick=>page.waitForFunction(t=>frameState.position===t && !frameState.tick,tick);
        const panel=name=>page.waitForFunction(s=>frameState.panel===s,name);
        const open=async view=>{
            if(mobile) await click('menu');
            await click(view);
            await panel(view);
        };
        const pixels=async()=>{
            const shot=await page.screenshot();
            const color=await page.evaluate(async b64=>{
                const bmp=await createImageBitmap(await (await fetch('data:image/png;base64,'+b64)).blob());
                const ctx=new OffscreenCanvas(180,100).getContext('2d');
                ctx.drawImage(bmp,0,0,180,100);
                const data=ctx.getImageData(0,0,180,100).data;
                let orange=0,light=0;
                for(let i=0;i<data.length;i+=4){
                    if(data[i]>180&&data[i+2]<115) orange++;
                    if(data[i+2]>175) light++;
                }
                return {orange,light};
            },shot.toString('base64'));
            assert.ok(color.light>40&&color.orange>200,JSON.stringify(color));
        };
        await pixels();
        await click('sound');assert.equal(await page.getAttribute('#sound','aria-pressed'),'true');
        await click('sound');assert.equal(await page.getAttribute('#sound','aria-pressed'),'false');
        if(!mobile){
            await page.keyboard.press('Tab');
            assert.equal(await page.evaluate(()=>frameState.focus),'home');
            await page.keyboard.press('Tab');
            await page.keyboard.press('Shift+Tab');
            assert.equal(await page.evaluate(()=>frameState.focus),'home');
            await page.keyboard.press('Tab');
            await page.keyboard.press('Control+Enter');
            assert.equal(await page.getAttribute('#sound','aria-pressed'),'false');
            await page.keyboard.press('Space');
            assert.equal(await page.getAttribute('#sound','aria-pressed'),'true');
            await page.keyboard.press('Enter');
            assert.equal(await page.getAttribute('#sound','aria-pressed'),'false');
            await page.mouse.click(840,230,{button:'right'});
            assert.equal(await page.evaluate(()=>frameState.tick),false);
            await page.mouse.move(840,230);
            await page.mouse.down();
            await page.waitForFunction(()=>frameState.uniforms.inspect===1000);
            await page.mouse.up();
            await page.waitForFunction(()=>frameState.uniforms.inspect===0);
            await page.mouse.down();
            await page.mouse.move(830,110);
            await page.mouse.up();
            await page.waitForFunction(()=>frameState.position>10);
            await page.keyboard.press('Home');await at(0);
            await page.mouse.wheel(0,410);
            await page.waitForFunction(()=>frameState.position>50);
            assert.equal(await page.evaluate(()=>scrollY),0);
            await page.keyboard.press('Home');await at(0);
            await click('full');await page.waitForFunction(()=>!!document.fullscreenElement);
            await click('full');await page.waitForFunction(()=>!document.fullscreenElement);
        } else {
            const client=await page.context().newCDPSession(page);
            const finger=(type,y)=>client.send('Input.dispatchTouchEvent',{type,touchPoints:y?[{x:90,y}]:[]});
            await finger('touchStart',610);
            await finger('touchCancel');
            assert.equal(await page.evaluate(()=>frameState.tick),false);
            await finger('touchStart',610);
            await finger('touchMove',350);
            await finger('touchEnd');
            await page.waitForFunction(()=>frameState.position>80);
            await click('home');await at(0);
        }
        await click('next');await at(560);
        await click('specimen');await panel('detail');
        assert.ok(await page.evaluate(()=>frameState.items.some(n=>n.label==='Pacific sea nettle')));
        if(mobile){
            await page.setViewportSize({width:844,height:390});
            await page.waitForFunction(()=>frameState.controls.find(k=>k.id==='close')?.x>700);
            await panel('detail');assert.ok(await validate());
            await page.setViewportSize({width,height});
            await page.waitForFunction(()=>frameState.controls.find(k=>k.id==='close')?.x<390);
            await panel('detail');assert.ok(await validate());
        }
        await click('close');await at(560);
        await click('zone1');await at(1450);
        await open('guide');await click('card2');await panel('detail');
        await click('visit');await at(2420);
        await open('about');assert.ok(await validate());
        await page.keyboard.press('Escape');await panel('');await at(2420);
        if(!mobile){
            const k=await control('scrub');
            await page.mouse.move(k.x+k.w/2,k.y+k.h*.8);
            await page.mouse.down();
            await page.mouse.move(k.x+k.w/2,k.y+k.h*.48,{steps:8});
            await page.mouse.up();
            await page.waitForFunction(()=>Math.abs(frameState.position-1440)<10);
            await page.keyboard.press('End');
        } else await click('next');
        await at(3000);
        await click('restart');await at(0);
        assert.deepEqual(errors,[]);
        console.log(width+' x '+height+' passed, including offline navigation and vector type');
        await page.close();
    }
} finally {await browser.close();}

// At 517 px high one wheel pixel advances one step. Walk the entire actual
// program through descent and ascent without mutating its private token.
const {openPlanProgram}=await import('../goo/wasm/enki.mjs');
const [pin,wasm]=await Promise.all(['site.pin.json','wisp.wasm'].map(async path=>
    (await fetch(new URL(path,url))).arrayBuffer()));
const program=await openPlanProgram({pin,wasm});
let token='',last=0;
const depths=[];
try {
    for(let i=0;i<=3000;i++) {
        const s=JSON.parse(program.call(token,i?'wheel':'init','1','0','0',String(i+1),'900','517','10'));
        token=s.token;
        assert.equal(s.position,i);
        assert.ok(i<=2600?s.depth>=last:s.depth<=last);
        assert.ok(s.uniforms.blend>=0 && s.uniforms.blend<=1000);
        assert.ok(s.items.filter(n=>n.kind==='plate').every(n=>n.alpha>=0&&n.alpha<=1000));
        if([0,1000,2000,2600,3000].includes(i)) depths.push(s.depth);
        last=s.depth;
    }
    assert.deepEqual(depths,[0,200,1000,2000,0]);
    console.log('All 3,001 steps passed');
} finally {program.close();}

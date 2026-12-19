// Exercise the live WASM textarea, its painted selection and caret, and real pointer hit tests.
import assert from 'node:assert/strict';
import {engine,launch} from './browser-test.mjs';

const after=process.env.GOO_WASM_URL || 'http://127.0.0.1:8767/';
const before=process.env.GOO_WASM_BASELINE_URL;
const backend=process.env.GOO_TEST_RENDERER || 'webgl2';
const text='minimum  Wi fi 🙂  level 23   '.repeat(8);
const id='textarea/main';
const browser=await launch();

async function check(base,dpr,verifyEdits) {
    const context=await browser.newContext({viewport:{width:840,height:720},deviceScaleFactor:dpr,reducedMotion:'reduce'});
    try {
        const page=await context.newPage();
        const imeTest=verifyEdits && dpr===1 && engine==='chromium';
        if (imeTest) await page.addInitScript(id=>{
            window.addEventListener('petafab:boot',e=>{
                window.edits=[];
                e.detail.observer={
                    dispatch(event) { if(event.type==='input' && event.id===id) window.edits.push(event); },
                    paint(_,state) { window.preview=state.preedit; }
                };
            },{once:true});
        },id);
        const url=new URL(base);
        url.search=new URLSearchParams({page:'component/textarea',renderer:backend});
        await page.goto(url.href);
        await page.locator('canvas[data-page="catalog/component/textarea"]').waitFor();
        if(verifyEdits && dpr===1) {
            // Test the shipped module with a counting texture sink, independent of presentation.
            const stats=await page.evaluate(async()=>{
                const {openText}=await import('/atlas.js');
                const {flags}=await import('/wasm/text-api.mjs');
                let uploads=0;
                const text=await openText({createGlyphTexture(){},destroyTexture(){},writeGlyph(){++uploads;}});
                const {api}=text,field=text.field('test');
                api.viewport(1,1);
                const line='a مرحباً שָׁלוֹם नमस्ते e\u0301 🙂 👩🏽‍🚀 1️⃣ 🇯🇵';
                function paint(value,caret,mode=0,size=18) {
                    const count=api.draw(field,text.store(value),0,size,1,0,8,23,-1,0,650,130,0,mode,caret,0,1,0,0);
                    if(count<1) throw Error('Missing glyph batch');
                    return count;
                }
                // One selection quad, one indivisible cluster, then a caret at its far edge.
                for (const cluster of ['1️⃣','❤️','👩🏽‍🚀','🇯🇵','e\u0301','क्‍ष']) {
                    const count=paint(cluster,cluster.length);
                    const tiles=new Float32Array(api.memory.buffer,api.batch(),20*count);
                    if(tiles[2]<=tiles[0] || Math.abs(tiles[2]-tiles.at(-20))>.01)
                        throw Error('Broken cluster advance for '+cluster);
                }
                paint(line,0,flags.Rtl);
                paint(line,0);
                const valid=new Set([...new Intl.Segmenter().segment(line)].map(g=>g.index));
                valid.add(line.length);
                const initial=api.shapes(),cold=uploads;
                for(const direction of [0,flags.Rtl]) {
                    paint(line,0,direction);
                    for(let i=0;i<2048;i++) {
                        const {index}=text.caretHit('test',i%500,10,{y:0,h:130});
                        if(!valid.has(index)) throw Error('Caret inside grapheme at '+index);
                        paint(line,index,direction);
                    }
                }
                const drag=[api.shapes()-initial,uploads-cold];
                paint(line+'Ω',line.length+1);
                const edit=[api.shapes()-initial,uploads-cold];
                paint('Outline',0,flags.Slug);
                const words=api.pathCount();
                paint('Outline',0,flags.Slug,46);
                text.clear();
                // Mount a real Foil-emitted command after closing its source
                // heap. An atlas reset or density change must invalidate it.
                const {openWebScene}=await import('/wasm/prepared-scene.mjs');
                const get=async name=>(await fetch('/wasm/'+name)).blob();
                const app=await openWebScene({wasm:await get('wisp.wasm'),pin:await get('gallery.p6'),
                    story:'catalog',page:'component/button',display:true});
                const scene=app.dispatch({type:'viewport',width:1000,height:720});
                app.close();
                const link=scene.items.find(i=>i.id==='component/button/variant/Link');
                if(!link || link.lines || link.ink || !scene.display.length) throw Error('Expected compiled paint only');
                const dst=api.beginList(650,130,1,scene.display.length);
                new Uint8Array(api.memory.buffer,dst,scene.display.length).set(scene.display);
                new Uint32Array(api.memory.buffer,dst+scene.display.length,1)[0]=link.paintAt|1;
                api.shift(0,0,0,0,650,130,8,0,640,130);
                if(api.mount()<0) throw Error('Missing retained command');
                const frame=(scale,hover=-1)=>{
                    api.viewport(scale,scale);
                    if(api.render(scale,0,-1,hover,-1,0,0,0,0,0,0)<1) throw Error('Empty retained label');
                    const red=new Float32Array(api.memory.buffer,api.batch(),20)[8];
                    if(Math.round(red*255)!==(hover===0?64:23)) throw Error('Stale retained label color');
                };
                frame(1);
                const first=uploads;
                frame(1,0);
                frame(1);
                if(uploads!==first||api.displayStats(2)!==2) throw Error('Repeated paint rebuilt label');
                if(api.pick(7,30)!==-1||api.pick(8,30)!==0) throw Error('Clip and hit bounds differ');
                text.reset();
                frame(1);
                if(uploads<=first) throw Error('Reused evicted UVs');
                frame(2);
                if(api.displayStats(1)!==3) throw Error('Stale glyph scale');
                return {drag,edit,reused:words>0 && api.pathCount()===words};
            });
            assert.deepEqual(stats,{drag:[0,0],edit:[1,1],reused:true});
        }
        await page.locator('[id="'+id+'"]').focus();
        const input=page.locator('textarea');
        if (imeTest) {
            const ime=await context.newCDPSession(page);
            await input.fill('a😀b');
            await page.waitForFunction(()=>window.edits.at(-1)?.value==='a😀b');
            await input.evaluate(el=>{window.edits=[];el.setSelectionRange(1,3);});
            await ime.send('Input.imeSetComposition',{text:'中🙂文',selectionStart:1,selectionEnd:3});
            await page.waitForFunction(()=>window.preview==='a中🙂文b');
            // A virtual keyboard shrinks the surface before the IME commits.
            await page.setViewportSize({width:840,height:480});
            await page.waitForFunction(()=>document.querySelector('#gallery').height===480);
            assert.equal(await page.evaluate(()=>window.preview),'a中🙂文b');
            assert.equal(await page.evaluate(()=>window.edits.length),0,'Preedit published a draft');
            await ime.send('Input.insertText',{text:'😁'});
            await page.waitForFunction(()=>window.preview===undefined && window.edits.length);
            const edits=await page.evaluate(()=>window.edits.map(e=>[e.value,e.editBegin,e.editEnd]));
            assert.deepEqual(edits,[['a😁b',1,5]],'One committed edit at UTF-8 boundaries');
            await ime.detach();
            await page.setViewportSize({width:840,height:720});
            await page.waitForFunction(()=>document.querySelector('#gallery').height===720);
        }
        await input.fill(text);
        const {lines,bounds}=await page.evaluate(async ({id,text})=>{
            // Read geometry/font from the actual component through its public prepared-scene API.
            const {openFoilScene}=await import('/wasm/browser-scene.mjs');
            const app=await openFoilScene();
            const snapshot=app.dispatch({type:'viewport',width:innerWidth,height:innerHeight});
            const field=snapshot.items.find(i=>i.id===id);
            const ctx=document.createElement('canvas').getContext('2d');
            // Use an independent browser font oracle with the same shipped faces.
            // The engine registers no document fonts and never consults the OS.
            await Promise.all([field.font,'NotoEmoji'].map(async name=>{
                const loaded=await new FontFace(name,'url("./font/'+name+'.ttf")').load();
                document.fonts.add(loaded);
            }));
            const face='"'+field.font+'", "NotoEmoji"';
            ctx.font=field.size*devicePixelRatio+'px '+face;
            ctx.fontKerning='normal';
            ctx.textRendering='geometricPrecision';
            const lines=[];
            let at=0, used=0, stops=[], advance=0;
            const size=field.size, x=field.x+8;
            const finish=()=>lines.push({stops,top:field.y+6+lines.length*size*1.35,size});
            for (const ch of text) {
                // Shape each prefix of the short fixture. Isolated characters
                // lose kerning and ligature advances in the mixed-script run.
                const next=ctx.measureText(text.slice(0,at+ch.length)).width/devicePixelRatio;
                const w=next-advance;
                advance=next;
                if (used+w>field.w-16 && stops.length) {
                    finish(); used=0;stops=[];
                }
                if (!stops.length) stops.push({x,index:at});
                used+=w;at+=ch.length;
                stops.push({x:x+used,index:at});
            }
            finish();return {lines,bounds:{x:field.x,y:field.y,w:field.w,h:field.h}};
        },{id,text});
        assert.ok(lines.length>=3);
        const settled=()=>page.evaluate(()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve))));
        const state=()=>input.evaluate(el=>[el.selectionStart,el.selectionEnd,el.selectionDirection]);
        await settled();
        const y=line=>line.top+line.size*.6;
        const breaks=[];
        const regressions=[];
        const expectInteraction=(name,ok)=>{if (!ok) regressions.push(name);};
        async function caretAtWrap(clickEnd) {
            const prev=lines[0],next=lines[1];
            const endpoints=[{x:prev.stops.at(-1).x,top:prev.top},{x:next.stops[0].x,top:next.top}];
            const target=endpoints[clickEnd?0:1];
            await page.mouse.click(target.x,target.top+prev.size*.6);
            await settled();
            const shot=(await page.screenshot()).toString('base64');
            const stems=await page.evaluate(async ({shot,endpoints,size})=>{
                const image=await createImageBitmap(await (await fetch('data:image/png;base64,'+shot)).blob());
                const scan=new OffscreenCanvas(image.width,image.height).getContext('2d');
                scan.drawImage(image,0,0);
                const {data}=scan.getImageData(0,0,image.width,image.height);
                const scale=image.width/innerWidth;
                return endpoints.map(({x,top})=>{
                    const start=Math.ceil(top*scale)+1,end=Math.floor((top+size)*scale)-1;
                    let coverage=0;
                    for(let px=Math.floor(x*scale)-1;px<=Math.ceil((x+1)*scale)+1;px++) {
                        let dark=0;
                        for(let py=start;py<end;py++) if(data[4*(py*image.width+px)]<190) dark++;
                        coverage=Math.max(coverage,dark/(end-start));
                    }
                    return coverage>.85;
                });
            },{shot,endpoints,size:prev.size});
            expectInteraction(clickEnd?'upstream wrap caret':'downstream wrap caret',
                stems[clickEnd?0:1] && !stems[clickEnd?1:0]);
            return stems;
        }
        for (const line of lines) {
            const first=line.stops[0];
            await page.mouse.click(first.x+.2,y(line));
            const [start,end]=await state();
            assert.equal(start,first.index,'Pointer at wrapped line start');assert.equal(end,start);
            breaks.push(start);
        }
        // Shift movement uses the column and endpoints of the painted visual rows.
        const start=lines[0].stops[8];
        const nearest=(line,x)=>line.stops.reduce((best,stop)=>
            Math.abs(stop.x-x)<Math.abs(best.x-x)?stop:best);
        await page.mouse.click(start.x,y(lines[0]));await settled();
        await page.keyboard.press('Shift+ArrowDown');
        const down=nearest(lines[1],start.x);
        expectInteraction('Shift+Down across wrap',(await state())[1]===down.index);
        await page.keyboard.press('Shift+ArrowUp');
        expectInteraction('Shift+Up restores anchor',(await state()).slice(0,2).every(i=>i===start.index));
        await page.keyboard.press('Shift+End');
        expectInteraction('Shift+End to visual row end',(await state())[1]===lines[0].stops.at(-1).index);
        await page.keyboard.press('Shift+Home');
        expectInteraction('Shift+Home from upstream wrap',JSON.stringify(await state())===JSON.stringify([0,start.index,'backward']));
        await page.keyboard.press('Control+End');
        expectInteraction('Control+End to document end',(await state()).slice(0,2).every(i=>i===text.length));
        const wrapCarets=[await caretAtWrap(true),await caretAtWrap(false)];
        const a=lines[0].stops.at(-8), b=lines[1].stops[8];
        await page.mouse.dblclick(lines[0].stops[3].x,y(lines[0]));
        expectInteraction('double-click selects word',await input.evaluate(el=>
            el.value.slice(el.selectionStart,el.selectionEnd)==='minimum'));

        await page.mouse.move(a.x,y(lines[0]));await page.mouse.down();
        await page.mouse.move(b.x,y(lines[1]),{steps:3});await page.mouse.up();
        const forward=await state();
        assert.deepEqual(forward.slice(0,2),[a.index,b.index]);
        await settled();
        const shot=(await page.screenshot()).toString('base64');
        const bands=await page.evaluate(async ({shot,lines})=>{
            const image=await createImageBitmap(await (await fetch('data:image/png;base64,'+shot)).blob());
            const scan=new OffscreenCanvas(image.width,image.height).getContext('2d');
            scan.drawImage(image,0,0);
            const {data}=scan.getImageData(0,0,image.width,image.height);
            const scale=image.width/innerWidth;
            return lines.slice(0,2).map(line=>{
                const y=Math.floor(line.top*scale+1.5);
                let min=Infinity,max=-Infinity;
                for(let x=Math.floor(line.stops[0].x*scale);x<Math.ceil(line.stops.at(-1).x*scale);x++) {
                    const i=4*(y*image.width+x);
                    if(data[i]===197 && data[i+1]===217 && data[i+2]===236) {
                        min=Math.min(min,x);max=Math.max(max,x+1);
                    }
                }
                return [min,max];
            });
        },{shot,lines});
        const spans=[[a.x,lines[0].stops.at(-1).x],[lines[1].stops[0].x,b.x]];
        for (const [i,endpoints] of spans.entries()) {
            for (const [side,target] of endpoints.entries()) {
                assert.ok(Math.abs(bands[i][side]-target*dpr)<=2,
                    'Painted selection '+JSON.stringify({dpr,i,side,pixel:bands[i][side],expected:target*dpr}));
            }
        }
        await page.mouse.move(b.x,y(lines[1]));await page.mouse.down();
        await page.mouse.move(a.x,y(lines[0]),{steps:3});await page.mouse.up();
        assert.deepEqual(await state(),[a.index,b.index,'backward']);
        expectInteraction('editable focus after drag',await input.evaluate(el=>el===document.activeElement));
        await page.keyboard.insertText('Q');
        expectInteraction('type over backward selection',await input.inputValue()===text.slice(0,a.index)+'Q'+text.slice(b.index));
        expectInteraction('caret after replacement',(await state())[1]===a.index+1);
        await input.fill(text);await settled();
        await page.mouse.move(b.x,y(lines[1]));await page.mouse.down();
        await page.mouse.move(lines[0].stops.at(-1).x,lines[0].top-30,{steps:2});await page.mouse.up();
        expectInteraction('drag above field starts at document start',(await state())[0]===0);
        await page.mouse.move(a.x,y(lines[0]));await page.mouse.down();
        await page.mouse.move(lines[0].stops[0].x,bounds.y+bounds.h+20,{steps:2});await page.mouse.up();
        expectInteraction('drag below field reaches document end',(await state())[1]===text.length);
        const paragraphs=Array.from({length:48},(_,i)=>'Row '+String(i).padStart(2,'0')+' · drag to select');
        const long=paragraphs.join('\n');
        await input.fill(long);
        const center=long.indexOf('Row 24');
        async function dragToEnd(down) {
            await input.focus();
            await input.evaluate((el,at)=>el.setSelectionRange(at,at),center);
            await settled();
            const x=lines[0].stops[0].x+6;
            await page.mouse.move(x,bounds.y+bounds.h/2);await page.mouse.down();
            const [anchor]=await state();
            expectInteraction('mid-document caret visible',Math.abs(anchor-center)<12*(paragraphs[0].length+1));
            await page.mouse.move(x,down?bounds.y+bounds.h+30:bounds.y-30,{steps:3});
            try {
                await page.waitForFunction(down=>{
                    const el=document.querySelector('textarea');
                    return down?el.selectionEnd===el.value.length:el.selectionStart===0;
                },down,{timeout:verifyEdits?7000:500});
                const [start,end]=await state();
                expectInteraction('preserve anchor while autoscrolling',down?start===anchor:end===anchor);
            } catch(error) {
                if(error.name!=='TimeoutError') throw error;
                regressions.push('autoscroll to document '+(down?'end':'start'));
            } finally {await page.mouse.up();}
        }
        await dragToEnd(true);await dragToEnd(false);
        console.log(JSON.stringify({base,dpr,wrapCarets,regressions}));
        if (verifyEdits) assert.deepEqual(regressions,[]);
        return {breaks,selection:forward.slice(0,2),paintedBands:bands};
    } finally {await context.close();}
}

try {
    for(const dpr of [1,1.25,2]) {
        const baseline=before && await check(before,dpr,false);
        const result=await check(after,dpr,true);
        if(baseline) assert.deepEqual(result,baseline,'Snap changed line breaks, selection, or painted highlight');
        console.log(JSON.stringify({dpr,...result}));
    }
} finally {await browser.close();}

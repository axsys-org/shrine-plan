import assert from 'node:assert/strict';
import {createRequire} from 'node:module';

const require=createRequire(import.meta.url);
const {chromium}=require(process.env.PLAYWRIGHT_PACKAGE || 'playwright');
const base=process.env.GOO_WASM_URL || 'http://127.0.0.1:8767/';
const browser=await chromium.launch({executablePath:process.env.CHROMIUM,args:process.env.GOO_BROWSER_FLAGS?.split(' ') || ['--use-angle=gl']});
try {
    for(const slug of ['base/text-view','component/text-view']){
        const context=await browser.newContext({viewport:{width:1000,height:720},deviceScaleFactor:1});
        const page=await context.newPage();
        // Test-only instrumentation. Observe the input handed to Foil and the scene handed to the real GPU painter.
        await page.route('**/client.js',async route=>{
            const response=await route.fetch(), original=await response.text();
            const js=original.replace(/function setScene\(next[^)]*\) \{/,match=>match+' window.dragProbe.source=next;')
                .replace('const {event, revision} = queue.shift();','const {event, revision} = queue.shift();const probeStart=performance.now();')
                .replace(/            setScene\(next(?:,event)?\);/,match=>'            window.dragProbe.events.push({e:event,ms:performance.now()-probeStart});'+match);
            assert.ok(js.includes('ms:performance.now()-probeStart'));
            await route.fulfill({response,body:js});
        });
        await page.route('**/paint.js',async route=>{
            const response=await route.fetch(), original=await response.text();
            const js=original.replace('draw(next,state={}) {','draw(next,state={}) { window.dragProbe.paint=next;');
            assert.notEqual(js,original);await route.fulfill({response,body:js});
        });
        await page.addInitScript(()=>{
            const a=window.dragProbe={events:[],frames:[],last:null};
            const sample=e=>{
                if (e.buttons!==1) return;
                // A raw update and its coalesced pointermove describe the
                // same hardware event. Time it once, from its first delivery.
                if (e.type==='pointermove' && a.raw===e.timeStamp) return;
                if (e.type==='pointerrawupdate') a.raw=e.timeStamp;
                a.last={stamp:e.timeStamp,t:performance.now(),x:e.clientX,y:e.clientY};
            };
            addEventListener('pointerrawupdate',sample,true);
            addEventListener('pointermove',sample,true);
            addEventListener('goobase-frame',()=>{if(a.last){a.frames.push({...a.last,ms:performance.now()-a.last.t,total:performance.now()-a.last.stamp});a.last=null;}},true);
        });
        await page.goto(new URL('?renderer=webgl2&page='+slug,base).href);
        await page.locator('canvas[data-page="catalog/'+slug+'"]').waitFor();
        const geometry=await page.evaluate(()=>{
            const scene=dragProbe.source;
            const control=scene.items.find(n=>n.textSelection);
            const first=scene.items.find(n=>n.id.endsWith('/run/0') && n.kind==='text' && n.w>60 && n.x<control.x+control.w-60 && !scene.items.some(other=>other.id===n.id.slice(0,-1)+'1') && !scene.items.some(other=>other.id===n.id+'/line'));
            const line=first.lines[0];
            return {control:{x:control.x,y:control.y,w:control.w,h:control.h,id:control.id},x:line.x+3,y:line.baseline-first.size/2,w:first.w,first:line.text};
        });
        const p95=values=>values.length?Number(values.toSorted((a,b)=>a-b)[Math.ceil(values.length*.95)-1].toFixed(2)):null;
        const {x,y,w,control}=geometry, count=24;
        await page.mouse.move(x,y);await page.mouse.down();
        await page.waitForFunction(()=>dragProbe.events.some(row=>row.e.phase==='begin'));
        const [hint,rows,rich]=await page.evaluate(()=>{
            const n=dragProbe.source.items.find(i=>i.textSelection);
            const rows=n.readerGeometry?.rows.map(row=>{
                const span=row.spans[0];
                return row.spans.length===1 && span.bytes.length===span.bytes.at(-1)-span.bytes[0]+1
                    ? {...span,index:row.index,top:row.top-n.readerGeometry.offset,height:row.height,begin:span.bytes[0]}
                    : {index:row.index,stops:[]};
            });
            return [n.selectionPreview || !!n.readerGeometry,rows || n.selectionRows,!!n.readerGeometry];
        });
        if(process.env.GOO_REQUIRE_PREVIEW)assert.ok(hint,slug+' expected selection preview: '+JSON.stringify(geometry));
        await page.evaluate(()=>{dragProbe.frames.length=0; dragProbe.events.length=0;});
        for(let i=1;i<=count;i++){
            const pos=Math.round(x+Math.min(110,w-6)*i/count);
            await page.mouse.move(pos,Math.round(y));
            await page.evaluate(()=>new Promise(done=>requestAnimationFrame(()=>requestAnimationFrame(done))));
        }
        const data=await page.evaluate(()=>{
            const a=dragProbe,hi=a.paint.items.filter(n=>n.id.endsWith('/highlight')&&n.w>0);
            return {syncCalls:a.events.filter(v=>v.e.type==='drag'&&v.e.phase==='move').map(v=>v.ms),samples:a.frames.map(f=>f.ms),total:a.frames.map(f=>f.total),hi:hi.map(i=>[i.id,i.x,i.y,i.w,i.h])};
        });
        assert.ok(data.hi.length,slug+' has no painted selection');
        assert.ok(data.samples.length>4,slug+' did not paint intermediate positions');
        if (process.env.GOO_REQUIRE_PREVIEW) assert.equal(data.syncCalls.length,0,slug+' same-line motion dispatched to Foil');
        await page.mouse.up();
        await page.waitForFunction(()=>dragProbe.events.some(row=>row.e.phase==='end'));
        const settled=await page.evaluate(()=>dragProbe.source.items.filter(n=>n.id.endsWith('/highlight')&&n.w>0).map(i=>[i.id,i.x,i.y,i.w,i.h]));
        assert.deepEqual(settled,data.hi,slug+' release alignment');
        if (process.env.GOO_REQUIRE_PREVIEW) {
            assert.ok(rich,'Missing rich text geometry');
            const read=()=>page.evaluate(()=>dragProbe.source.items.find(n=>n.textSelection).readerGeometry);
            const highlights=()=>dragProbe.paint.items.filter(n=>n.id.endsWith('/highlight') && n.w>0).map(n=>[n.id,n.x,n.y,n.w,n.h]);
            const position=(doc,row,span,i)=>[control.x+span.stops.at(i),control.y+row.top-doc.offset+Math.floor(row.height/2)];
            async function verify(label,from,to,expectedCopy=null,bench=false) {
                await page.evaluate(()=>{dragProbe.events.length=0;dragProbe.frames.length=0;});
                await page.mouse.move(...from);await page.mouse.down();
                const early=bench && !!process.env.GOO_EARLY_DRAG;
                if (!early) await page.waitForFunction(()=>dragProbe.events.some(v=>v.e.phase==='begin'));
                await page.evaluate(()=>{dragProbe.frames.length=0;});
                const steps=bench?count:1;
                for (let i=1;i<=steps;i++) {
                    await page.mouse.move(...from.map((v,j)=>Math.round(v+(to[j]-v)*i/steps)));
                    await page.evaluate(()=>new Promise(done=>requestAnimationFrame(()=>requestAnimationFrame(done))));
                }
                const local=await page.evaluate(highlights);
                assert.ok(local.length,label+' missing selection');
                if (bench) {
                    const frames=await page.evaluate(()=>dragProbe.frames);
                    assert.ok(frames.length>=3,label+' insufficient painted frames');
                    console.log(JSON.stringify({slug,label,early,moves:steps,changedFrames:frames.length,
                        handlerStartToFrameP95:p95(frames.map(f=>f.ms)),eventToFrameP95:p95(frames.map(f=>f.total))}));
                }
                assert.equal(await page.evaluate(()=>dragProbe.events.filter(v=>v.e.phase==='move').length),0,label+' reran Foil');
                if (expectedCopy) {
                    await page.keyboard.press('Control+c');
                    await page.waitForFunction(()=>typeof dragProbe.source.copyText==='string');
                    assert.equal(await page.evaluate(()=>dragProbe.source.copyText),expectedCopy,label+' copy');
                }
                await page.mouse.up();
                await page.waitForFunction(()=>dragProbe.events.some(v=>v.e.phase==='end'));
                const actual=await page.evaluate(()=>dragProbe.source.items.filter(n=>n.id.endsWith('/highlight') && n.w>0).map(n=>[n.id,n.x,n.y,n.w,n.h]));
                assert.deepEqual(actual,local,label+' geometry changed on release');
                assert.equal(await page.evaluate(()=>dragProbe.source.openUrl),undefined,label+' drag activated a link');
                if (expectedCopy) {
                    await page.keyboard.press('Control+c');
                    await page.waitForFunction(()=>typeof dragProbe.source.copyText==='string');
                    assert.equal(await page.evaluate(()=>dragProbe.source.copyText),expectedCopy,label+' released copy');
                }
            }
            const doc=await read();
            const lineWith=async text=>{
                const id=await page.evaluate(text=>dragProbe.source.items.find(n=>n.lines?.[0].text.includes(text) && n.id.includes('/run/'))?.id,text);
                const row=doc.rows.find(row=>row.spans.some(s=>s.before===id));
                assert.ok(row,slug+' missing '+text);
                return {row,span:row.spans.find(s=>s.before===id)};
            };
            if(slug==='base/text-view') {
                const {row}=await lineWith('BOLD');
                await verify('mixed styles',position(doc,row,row.spans[0],1),position(doc,row,row.spans.at(-1),-1),null,true);
                // Release immediately, without waiting for the worker's begin reply.
                await page.evaluate(()=>{dragProbe.events.length=0;});
                await page.mouse.move(...position(doc,row,row.spans[0],0));
                await page.mouse.down();
                await page.mouse.move(...position(doc,row,row.spans[1],-1));
                await page.mouse.up();
                await page.waitForFunction(()=>dragProbe.paint.items.some(n=>n.id.endsWith('/highlight') && n.w>0));
                const quick=await page.evaluate(highlights);
                await page.waitForFunction(()=>dragProbe.events.some(v=>v.e.phase==='end'));
                assert.deepEqual(await page.evaluate(highlights),quick,'Immediate release lost highlight');
                const {row:linkRow,span:link}=await lineWith('open this');
                await verify('link to mixed paragraph',position(doc,linkRow,link,-2),position(doc,row,row.spans[0],2));
            } else {
                const {row,span}=await lineWith('简体中文');
                await verify('UTF-8 link',position(doc,row,span,-1),position(doc,row,span,0),'简体中文');
                const {row:linkRow,span:link}=await lineWith('https://gp');
                await verify('rich link',position(doc,linkRow,link,-1),position(doc,linkRow,link,1),null,true);
            }
            const pair=rows.find((n,i)=>n.stops.length>6 && rows[i+1]?.stops.length>6 &&
                n.top>18 && rows[i+1].begin===n.bytes.at(-1)+1 && rows[i+1].top+rows[i+1].height<=control.h-16);
            if (pair) {
                const other=rows[rows.indexOf(pair)+1];
                const from=position(doc,other,other,6),to=position(doc,pair,pair,1);
                const text=await page.evaluate(([a,b])=>{
                    const runs=[a,b].map(id=>dragProbe.source.items.find(n=>n.id===id).lines[0].text);
                    return runs[0].slice(1)+'\n'+runs[1].slice(0,6);
                },[pair.before,other.before]);
                await verify('two-line backward',from,to,text);
            }
            if(slug==='base/text-view') {
                await page.mouse.move(control.x+60,control.y+90);
                // Wayland may scale injected wheel deltas. Target the table using
                // the same CSS-pixel delta on headless and desktop Chromium.
                const wheel=deltaY=>page.evaluate(({x,y,deltaY})=>document.querySelector('canvas')
                    .dispatchEvent(new WheelEvent('wheel',{clientX:x,clientY:y,deltaY,cancelable:true})),
                    {x:control.x+60,y:control.y+90,deltaY});
                await wheel(2370);
                await page.waitForFunction(()=>dragProbe.source.items.find(n=>n.textSelection).readerGeometry.offset===2370);
                const table=await read();
                const header=table.rows.find(r=>r.lock && r.top>table.offset+40 && r.spans[0]?.stops.length>5);
                assert.ok(header,'Missing table cell');
                const start=position(table,header,header.spans[0],0);
                await verify('table cell bounded drag',start,[control.x+control.w-24,start[1]],'Header 1');
                await wheel(-2370);
                await page.waitForFunction(()=>dragProbe.source.items.find(n=>n.textSelection).readerGeometry.offset===0);
            }
        }
        // Cross into the lower edge, hold still for multiple ticks, then release at that same coordinate.
        await page.mouse.move(x,y);await page.mouse.down();
        const initialOffset=await page.evaluate(id=>dragProbe.source.scrollPanes.find(p=>p.id===id)?.offset,control.id.replace('/selection','/scroll'));
        await page.mouse.move(x+35,Math.min(718,control.y+control.h+9));
        const scrollId=control.id.replace('/selection','/scroll');
        await page.waitForFunction(([id,initial])=>dragProbe.source.scrollPanes.find(p=>p.id===id)?.offset>initial,[scrollId,initialOffset]);
        await page.mouse.up();
        await page.waitForFunction(()=>!dragProbe.source.tick);
        const ended=await page.evaluate(id=>dragProbe.source.scrollPanes.find(p=>p.id===id)?.offset,scrollId);
        await page.waitForTimeout(70);
        assert.equal(await page.evaluate(id=>dragProbe.source.scrollPanes.find(p=>p.id===id)?.offset,scrollId),ended);
        console.log(JSON.stringify({slug,label:geometry.first,moves:count,foilMoves:data.syncCalls.length,dispatchP95:p95(data.syncCalls),changedFrames:data.total.length,handlerStartToFrameP95:p95(data.samples),eventToFrameP95:p95(data.total),autoscrollOffset:ended,preview:!!hint}));
        await context.close();
    }
} finally {await browser.close();}

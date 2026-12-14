import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {resolve} from 'node:path';
const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE||'playwright');
const browser=await chromium.launch({executablePath:process.env.CHROMIUM});
try {
    for(const [width,height,mobile] of [[1366,800,false],[390,844,true]]) {
        const page=await browser.newPage({viewport:{width,height},isMobile:mobile,hasTouch:mobile});
        page.setDefaultTimeout(8000);
        const errors=[];
        page.on('pageerror',e=>{errors.push(e.message);console.error(e.message)});
        await page.addInitScript(()=>addEventListener('petafab:boot',({detail})=>{
            detail.observer={reply(op,packet,state,plates) {
                window.handbook=packet;
                window.plates=plates;
                if(op==='resize') window.updates=Object.keys(packet.plates??{});
            }};
        }));
        await page.goto(process.env.DOCS_URL||'http://127.0.0.1:8771/');
        const at=n=>page.waitForFunction(n=>window.handbook?.page===n,n);
        await at(0);
        const snap=async name=>{
            if(process.env.GOO_SCREENSHOTS) await page.screenshot({path:resolve(process.env.GOO_SCREENSHOTS,'docs-'+width+'-'+name+'.png')});
        };
        await snap('start');
        if(mobile) {
            await page.touchscreen.tap(320,32);
            await page.waitForFunction(()=>handbook.menu);
            await snap('contents');
            await page.touchscreen.tap(120,86+8*43+15);
        } else {
            await page.mouse.click(112,86+8*43+15);
        }
        await at(8);await snap('mobile');
        await page.keyboard.press('ArrowRight');await at(9);
        if(mobile) await page.touchscreen.tap(340,815);
        else await page.mouse.click(1300,775);
        await at(0);
        // Width-only centering, text reflow, crossing the sidebar breakpoint, and
        // height-only changes. A resize must not blank the canvas before presentation.
        await page.evaluate(()=>{
            const c=document.querySelectorAll('canvas')[1];
            window.emptyFrames=0;
            // The host's resize listener has run, but the animation callback hasn't.
            addEventListener('resize',()=>{
                if(c.getContext('2d').getImageData(1,1,1,1).data[3]!==255) emptyFrames++;
            });
        });
        const resize=async(w,h,expected)=>{
            await page.setViewportSize({width:w,height:h});
            await page.waitForFunction(([w,h])=>innerWidth===w && innerHeight===h &&
                handbook.items?.[0].w===w && handbook.items[0].h===h,[w,h]);
            const sample=await page.evaluate(()=>{
                const canvas=document.querySelectorAll('canvas')[1];
                const w=Math.round(innerWidth*devicePixelRatio),h=Math.round(innerHeight*devicePixelRatio);
                const pixel=canvas.getContext('2d').getImageData(w-2,h-2,1,1).data;
                const slack=[canvas.width-w,canvas.height-h];
                if(slack.some(n=>n<0||n>=512)) throw Error('Invalid backing size '+slack);
                if(handbook.runs) throw Error('Same chapter sent glyphs again on resize');
                const dx=handbook.items[1].dx;
                return {updates,alpha:pixel[3],overflow:plates[0].filter(n=>
                    n.kind==='instances' && dx+n.x+n.w>innerWidth).map(n=>n.label)};
            });
            assert.deepEqual(sample,{updates:expected,alpha:255,overflow:[]});
        };
        if(!mobile) {
            await resize(1210,800,[]);
            await resize(980,800,['0']);
            await resize(849,800,['0']);
            await resize(850,800,['0','1']);
            await resize(850,490,['1']);
            await resize(390,844,['0']);
        }
        await resize(390,540,[]);
        assert.equal(await page.evaluate(()=>emptyFrames),0);
        await page.mouse.move(130,250);
        await page.mouse.wheel(0,360);
        await page.waitForFunction(()=>handbook.scroll>0);
        await page.keyboard.press('ArrowRight');await at(1);
        assert.equal(await page.evaluate(()=>handbook.scroll),0);
        assert.deepEqual(errors,[]);
        await page.close();
        console.log(width,'handbook navigation, layout, scroll and resize passed');
    }
} finally {await browser.close();}

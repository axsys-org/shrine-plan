// Compare the deployed Slang variants against the same real Foil gallery.
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {mkdir,writeFile} from 'node:fs/promises';
import {join} from 'node:path';
const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE||'playwright');
const [origin=process.env.GOO_WASM_URL||'http://127.0.0.1:8767/',out=process.env.GOO_SCREENSHOTS]=process.argv.slice(2);
const url=new URL(origin);
assert.ok(['localhost','127.0.0.1','[::1]'].includes(url.hostname),'Use a local gallery');
if(out) await mkdir(out,{recursive:true});
const viewport={width:1000,height:900};
const browser=await chromium.launch({executablePath:process.env.CHROMIUM,
    args:process.env.GOO_BROWSER_FLAGS?.split(' ').filter(Boolean)||['--enable-unsafe-webgpu','--use-angle=gl']});
const names=['dock','avatar','checkbox','input','effects'];
const story=name=>name==='effects'?name:'component/'+name;
async function replay(renderer){
    const page=await browser.newPage({viewport,deviceScaleFactor:1,reducedMotion:'reduce'});
    try {
        const errors=[];
        page.on('pageerror',e=>errors.push(e.message));
        url.search=new URLSearchParams({renderer,page:'component/dock',inspect:'1'});
        await page.goto(url.href);
        const ready=slug=>page.locator('canvas[data-page="catalog/'+story(slug)+'"][data-renderer="'+renderer+'"]').waitFor();
        await ready('dock');
        await page.context().setOffline(true);
        const control=id=>page.evaluate(async id=>(await petafab.describe()).controls.find(c=>c.id===id),id);
        const click=async id=>{
            const {x,y,w,h}=(await control(id)).bounds;
            await page.mouse.click(x+w/2,y+h/2);
        };
        const shots={};
        for(const name of names){
            if(name!=='dock'){
                await page.keyboard.press('Control+k');
                await page.locator('canvas[data-page="catalog"]').waitFor();
                await page.locator('textarea').fill(story(name));
                await page.locator('[id="catalog/go/'+story(name)+'"]').waitFor({state:'attached'});
                await page.keyboard.press('Enter');
                await ready(name);
            }
            if(name==='checkbox'){
                const id='component-choice/checkbox/updates';
                await click(id);
                await page.locator('[id="'+id+'"][aria-checked="true"]').waitFor({state:'attached'});
            }
            if(name==='input'){
                const id='component-field/input/email';
                await click(id);
                await page.keyboard.insertText('local@example.com');
                await page.keyboard.press('Shift+ArrowLeft');
                await page.keyboard.insertText('M');
                assert.equal((await control(id)).value,'local@example.coM');
            }
            shots[name]=await page.screenshot(out?{path:join(out,renderer+'-'+name+'.png')}:{});
            if(name==='effects'){
                const word=(await control('fx/word')).bounds;
                const center=word.x+word.w/2, line=word.y+word.h/2;
                await page.mouse.move(center-65,line);
                await page.mouse.down();
                await page.mouse.move(center+74,line,{steps:5});
                await page.mouse.up();
                const selected=await page.locator('textarea').evaluate(t=>t.value.slice(t.selectionStart,t.selectionEnd));
                assert.ok(selected.length>0 && 'Prism'.includes(selected));
                const {x,y,h}=(await control('fx/blur')).bounds;
                await page.mouse.click(x+1,y+h/2);
                await page.waitForFunction(async()=>+(await petafab.describe()).controls.find(c=>c.id==='fx/blur').value===0);
                shots.sharp=await page.screenshot(out?{path:join(out,renderer+'-sharp.png')}:{});
            }
        }
        assert.deepEqual(errors,[]);
        return shots;
    }finally{await page.close();}
}
try {
    const a=await replay('webgpu'),b=await replay('webgl2');
    const page=await browser.newPage({viewport});
    const report={};
    for(const name of [...names,'sharp']){
        report[name]=await page.evaluate(async({name,shots})=>{
            const pixels=async bytes=>{
                const img=await createImageBitmap(new Blob([bytes],{type:'image/png'}));
                const ctx=new OffscreenCanvas(img.width,img.height).getContext('2d');
                ctx.drawImage(img,0,0);
                return ctx.getImageData(0,0,img.width,img.height).data;
            };
            const [a,b]=await Promise.all(shots.map(pixels));
            // Fixture regions at the fixed 1000×900 viewport. Blank or absent
            // glyphs and images should fail even if both renderers agree.
            const probe=name==='dock'?[246,53,90,39]:name==='avatar'?[554,225,46,46]:
                name==='effects'||name==='sharp'?[320,350,160,74]:null;
            let differences=0,local=0,dark=0;
            let edges=0;
            const colors=new Set();
            for(let i=0;i<a.length;i+=4){
                const changed=Math.abs(a[i]-b[i])>16||Math.abs(a[i+1]-b[i+1])>16||Math.abs(a[i+2]-b[i+2])>16;
                if(changed) differences++;
                if(!probe) continue;
                const x=i/4%innerWidth-probe[0],y=Math.floor(i/4/innerWidth)-probe[1];
                if(x<0||y<0||x>=probe[2]||y>=probe[3]) continue;
                if(changed) local++;
                if(x>0) edges+=Math.abs(a[i+1]-a[i-3]);
                if(Math.max(a[i],a[i+1],a[i+2])<150) dark++;
                colors.add(a[i]<<16|a[i+1]<<8|a[i+2]);
            }
            return {differences,local:probe?local/(probe[2]*probe[3]):0,dark,colors:colors.size,edges};
        },{name,shots:[new Uint8Array(a[name]),new Uint8Array(b[name])]});
        const metrics=report[name];
        assert.ok(metrics.differences<viewport.width*viewport.height*.01 && metrics.local<.05,name+' '+JSON.stringify(metrics));
    }
    assert.ok(report.dock.dark>60 && report.avatar.colors>100,JSON.stringify(report));
    assert.ok(report.effects.colors>100 && report.sharp.edges>report.effects.edges*1.5,JSON.stringify(report));
    if(out) await writeFile(join(out,'verified.json'),JSON.stringify(report,null,2)+'\n');
    console.log(report);
}finally{await browser.close();}


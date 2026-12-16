import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE||'playwright');
const gpu=process.env.PETAFAB_TEST_WEBGPU==='1';
const browser=await chromium.launch({
    executablePath:process.env.CHROMIUM||undefined,
    args:process.env.GOO_BROWSER_FLAGS?.split(' ').filter(Boolean)||(gpu?['--use-angle=gl','--enable-unsafe-webgpu']:['--use-angle=gl'])
});
async function exercise(mode) {
    const page=await browser.newPage({viewport:{width:1050,height:760}});
    // Both a missing API and a failed module load must preserve the pin.
    if(mode==='missing') await page.addInitScript(()=>{delete globalThis.Worker;});
    if(mode==='blocked') await page.route('**/gallery-worker.mjs',route=>route.abort('blockedbyclient'));
    if(gpu && mode==='worker') await page.addInitScript(()=>{
        const request=GPUAdapter.prototype.requestDevice;
        GPUAdapter.prototype.requestDevice=async function(...args){
            return window.testDevice=await request.apply(this,args);
        };
    });
    if(mode==='blocked') await page.addInitScript(()=>Object.defineProperty(navigator,'gpu',{value:undefined}));
    const errors=[],downloads=[];
    page.on('request',request=>{
        if(/\/(checkbox\.pin\.json|gallery\.p6|wisp\.wasm)$/.test(request.url())) downloads.push(request.url().split('/').pop());
    });
    page.on('pageerror',e=>errors.push(e.message));
    const url=new URL(process.env.GOO_WASM_URL);
    url.search=new URLSearchParams({renderer:mode==='blocked'?'auto':process.env.GOO_TEST_RENDERER||'auto',inspect:'1'});
    await page.goto(url.href);
    await page.waitForFunction(()=>!!window.petafab);
    const execution=await page.locator('#gallery').getAttribute('data-execution');
    assert.equal(execution,mode==='worker'?'worker':'main');
    assert.deepEqual(downloads.sort(),['gallery.p6','wisp.wasm'],'Fetch the interpreter and compiled pin once');
    const describe=()=>page.evaluate(()=>window.petafab.describe());
    const initial=await describe();
    const root=await page.evaluate(()=>window.petafab.inspectPin());
    assert.equal(root.hash,initial.pin);
    const ticket=(s,id)=>s.controls.find(c=>c.id===id).actions[0].ticket;
    const search=ticket(initial,'catalog/search');
    // Queue a real edit ahead of an old ticket, even while the filter runs locally.
    await page.mouse.click(75,95);
    await page.keyboard.type('checkbox');
    const edited=await describe();
    assert.equal(edited.controls.find(c=>c.id===search.id).value,'checkbox');
    if(mode==='blocked') assert.equal(await page.locator('#gallery').getAttribute('data-renderer'),'webgl2');
    if(gpu && mode==='worker' && !process.env.GOO_TEST_RENDERER) {
        assert.equal(await page.locator('#gallery').getAttribute('data-renderer'),'webgpu');
        await page.evaluate(()=>window.testDevice.destroy());
        await page.locator('#gallery[data-renderer="webgl2"]').waitFor();
        assert.deepEqual(await describe(),edited,'Changing the presenter must keep the same live session');
    }
    const invoke=(ticket,value)=>page.evaluate(([t,v])=>window.petafab.invoke(t,v),[ticket,value]);
    assert.equal((await invoke(search,'ignored')).status,409);
    assert.ok((await invoke(ticket(edited,search.id),'toolbar')).ok);
    const go=ticket(await describe(),'catalog/go/base/toolbar');
    assert.ok((await invoke(go)).ok);
    assert.equal((await describe()).page,'catalog/base/toolbar');
    assert.equal((await invoke(go)).status,409);
    assert.deepEqual(errors,[]);
    await page.close();
    console.log(mode+' → '+execution+': retained filter, guarded commands and navigation passed');
    return root.hash;
}
try {
    const hash=await exercise('worker');
    assert.equal(await exercise('blocked'),hash);
    assert.equal(await exercise('missing'),hash);
} finally {await browser.close();}

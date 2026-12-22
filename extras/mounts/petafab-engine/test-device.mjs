// Exercise the browser transport on the same installed host used by the guide.
// The recorder deliberately observes the wire, not private driver state.
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE||'playwright');
const webgpu=process.env.PETAFAB_TEST_WEBGPU==='1';
const browser=await chromium.launch({executablePath:process.env.CHROMIUM,
    args:webgpu?['--enable-unsafe-webgpu','--use-angle=gl']:[]});
try {
    const page=await browser.newPage({viewport:{width:390,height:844},isMobile:true,
        hasTouch:true,deviceScaleFactor:2});
    page.setDefaultTimeout(8000);
    const errors=[];
    page.on('pageerror',e=>errors.push(e.message));
    await page.addInitScript(()=>addEventListener('petafab:boot',({detail})=>{
        detail.observer={ready:host=>{window.site=host;}};
    }));
    await page.goto(process.env.DOCS_URL||'http://127.0.0.1:8771/');
    await page.waitForFunction(()=>window.site);
    assert.equal(await page.evaluate(()=>site.backend),'canvas2d');
    await page.evaluate(async()=>{
        site.close();
        const {mount}=await import('./engine/browser/host.mjs');
        const [back,canvas]=document.querySelectorAll('canvas');
        const mirror=document.querySelector('aside');
        window.events=[];
        let active=false;
        let state={value:'X🎨Y',anchor:5,caret:1};
        const program={
            call(token,op,x,y,key,time,w,h,flags) {
                if(op==='manifest') return '{"engine":1,"inlinePlates":true,"title":"Recorder"}';
                const sample={op,x:+x,y:+y,key,w:+w,h:+h,flags};
                events.push(sample);
                if(op==='down') active=true;
                if(op==='stop') active=false;
                if(op==='selection') state={...state,anchor:+x,caret:+y};
                return JSON.stringify({
                    token:'ok',capture:op==='down',
                    controls:[
                        {role:'textbox',id:'entry',label:'Message',...state},
                        {role:'checkbox',id:'disabled',label:'Disabled',checked:'mixed',enabled:false}
                    ],
                    focus:active?'entry':'',
                    textInput:active && {...state,x:40,y:64,w:1,h:20}
                });
            },
            close(){}
        };
        window.host=await mount({program,back,canvas,mirror,assets:new URL('assets/',document.baseURI)});
    });
    await page.touchscreen.tap(40,70);
    const target=page.locator('textarea#entry');
    const eventLog=()=>page.evaluate(()=>events);
    assert.deepEqual(await target.evaluate(el=>[
        el===document.activeElement,el.selectionStart,el.selectionEnd,el.selectionDirection,el.ariaLabel
    ]),[true,1,3,'backward','Message']);
    const touch=(await eventLog()).find(e=>e.op==='down');
    assert.equal(touch.flags.split('|')[1],'touch');
    assert.equal(touch.flags.split('|')[9],'2000');
    assert.equal(await page.locator('#disabled').getAttribute('aria-checked'),'mixed');
    assert.ok(await page.locator('#disabled').isDisabled());
    await target.evaluate(el=>el.setSelectionRange(3,4,'forward'));
    await page.waitForFunction(()=>events.some(e=>e.op==='selection' && e.x===5 && e.y===6 && e.key==='entry'));
    // CDP sends real browser IME events through the focused text control.
    const session=await page.context().newCDPSession(page);
    await session.send('Input.imeSetComposition',{text:'に',selectionStart:1,selectionEnd:1});
    await session.send('Input.imeSetComposition',{text:'日本',selectionStart:2,selectionEnd:2});
    await session.send('Input.insertText',{text:'日本'});
    await session.send('Input.imeSetComposition',{text:'中',selectionStart:1,selectionEnd:1});
    await session.send('Input.imeSetComposition',{text:'',selectionStart:0,selectionEnd:0});
    await page.keyboard.type('kk');
    await page.keyboard.press('Backspace');
    const log=await eventLog();
    assert.equal(log.filter(e=>e.op==='compositionstart').length,2);
    assert.equal(log.filter(e=>e.op==='compositionend').length,2);
    assert.ok(log.some(e=>e.op==='compositionupdate' && e.key==='日本'));
    assert.deepEqual(log.filter(e=>e.op==='beforeinput').map(e=>e.key),['日本','k','k']);
    assert.equal(log.filter(e=>e.op==='key' && e.key==='Backspace').length,1);
    await page.evaluate(()=>{
        document.querySelector('aside').style.padding='58px 2px 24px 3px';
        const v=visualViewport;
        // Headless Chromium has no real soft keyboard. Reproduce its geometry
        // signal, including a viewport panned to keep the IME target visible.
        Object.defineProperties(v,{height:{configurable:true,value:544},offsetTop:{configurable:true,value:50}});
        v.dispatchEvent(new Event('resize'));
    });
    await page.touchscreen.tap(40,90);
    const panned=await eventLog();
    const resized=panned.findLast(e=>e.op==='resize');
    assert.equal(resized.h,544);
    assert.deepEqual(resized.flags.split('|').slice(5,11),['8','2','0','3','2000','300']);
    assert.equal(panned.findLast(e=>e.op==='down').y,40);
    await page.evaluate(()=>{
        document.querySelector('aside').style.padding='';
        delete visualViewport.height;
        delete visualViewport.offsetTop;
        visualViewport.dispatchEvent(new Event('resize'));
        dispatchEvent(new PageTransitionEvent('pagehide',{persisted:true}));
        dispatchEvent(new PageTransitionEvent('pageshow',{persisted:true}));
    });
    await page.setViewportSize({width:844,height:390});
    await page.waitForFunction(()=>events.some(e=>e.op==='resize' && e.w===844 && e.h===390));
    assert.ok((await eventLog()).some(e=>e.op==='resume'));
    assert.equal(await target.evaluate(el=>el===document.activeElement),true);
    await page.evaluate(()=>host.send({op:'stop'}));
    assert.equal(await target.evaluate(el=>el===document.activeElement),false);
    const clean=await page.evaluate(()=>{
        host.close();
        const n=events.length;
        dispatchEvent(new KeyboardEvent('keydown',{key:'x'}));
        return n===events.length && !document.querySelector('aside *');
    });
    assert.ok(clean);
    // Probe real pixels on each usable backend. A lost pass must keep the
    // remaining stage (including the current Foil session) alive.
    const backend=await page.evaluate(async()=>{
        const {mount}=await import('./engine/browser/host.mjs');
        const [back,canvas]=document.querySelectorAll('canvas');
        const photo=document.createElement('canvas'),ctx=photo.getContext('2d');
        ctx.fillStyle='#ff0088';
        ctx.fillRect(0,0,photo.width,photo.height);
        const manifest={engine:1,title:'GPU',inlinePlates:true,textures:[{file:photo.toDataURL()}],
            wgsl:{uniforms:['gain'],samplers:1,source:`
                @group(0) @binding(0) var<uniform> gain:vec4f;
                @group(0) @binding(1) var filtering:sampler;
                @group(0) @binding(2) var img:texture_2d<f32>;
                @fragment fn main(@location(0) uv:vec2f)->@location(0) vec4f {
                    return textureSample(img,filtering,uv)*vec4f(gain.x,0,0,1);
                }`},
            fragment:'precision highp float; out vec4 frag; void main(){frag=vec4(0,0,1,1);}'};
        const program={call(_,op){return JSON.stringify(op==='manifest'?manifest:
            {token:'ok',still:0,uniforms:{gain:1000},samplers:[{texture:0,uniform:'img'}]});},close(){}};
        const adapter=globalThis.GPUAdapter?.prototype;
        const request=adapter?.requestDevice;
        if(request) adapter.requestDevice=async function(...args){return window.device=await request.apply(this,args);};
        try {
            window.host=await mount({program,back,canvas,mirror:document.querySelector('aside')});
        } finally {if(request) adapter.requestDevice=request;}
        return host.backend;
    });
    if(webgpu) assert.equal(backend,'webgpu',await page.evaluate(()=>host.fallback));
    const pixel=async rgba=>{
        const shot=await page.screenshot({clip:{x:10,y:10,width:1,height:1}});
        const color=await page.evaluate(async bytes=>{
            const c=new OffscreenCanvas(1,1).getContext('2d');
            c.drawImage(await createImageBitmap(new Blob([bytes],{type:'image/png'})),0,0);
            return [...c.getImageData(0,0,1,1).data];
        },new Uint8Array(shot));
        assert.deepEqual(color,rgba);
    };
    if(backend==='webgpu') {
        await pixel([255,0,0,255]);
        await page.evaluate(()=>device.destroy());
        await page.waitForFunction(()=>host.backend!=='webgpu');
    }
    if(await page.evaluate(()=>host.backend==='webgl2')) {
        await pixel([0,0,255,255]);
        await page.evaluate(()=>document.querySelector('canvas').getContext('webgl2').getExtension('WEBGL_lose_context').loseContext());
        await page.waitForFunction(()=>host.backend==='canvas2d');
    }
    await pixel([255,0,136,255]);
    await page.evaluate(()=>host.close());
    assert.deepEqual(errors,[]);
    console.log(backend,'to Canvas 2D fallback pixels passed');
    console.log('Mobile touch, UTF-8 selection, IME commit/cancel, keyboard viewport, lifecycle and teardown passed');
} finally {
    await browser.close();
}

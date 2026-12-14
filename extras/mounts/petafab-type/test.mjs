// Exercise real Wisp + HarfBuzz. Same assertions at the source, browser and SDL boundaries.
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {join,resolve} from 'node:path';
import {fileURLToPath,pathToFileURL} from 'node:url';
import {createRequire} from 'node:module';
import {openPlanProgram} from '../goo/wasm/plan.mjs';
import {createStage} from '../petafab-engine/core.mjs';
import {vectorLayer} from '../petafab-engine/vector.mjs';

const site=resolve(process.env.TYPE_SITE||fileURLToPath(new URL('../../../.check/petafab-type-demo',import.meta.url)));
const assets=join(site,'assets');
const {openTypography}=await import(pathToFileURL(join(site,'engine/typography.mjs')));
const config={pin:await readFile(join(site,'site.pin.json')),wasm:await readFile(join(site,'wisp.wasm'))};
const type=await openTypography(assets);
const stage=createStage(await openPlanProgram(config));
stage.setTypography(type);
const samples=[];
try {
    const spec=(text,width=0)=>({text,face:'mono',px:20,width});
    const gaps=text=>type.shape(spec(text)).gaps.map(g=>g.byte);
    assert.deepEqual(gaps(''),[0]);
    assert.deepEqual(gaps('a\r\nb\n'),[0,1,3,4,5]);
    assert.deepEqual(gaps('e\u0301'),[0,3]);
    assert.deepEqual(gaps('👩‍💻'),[0,11]);
    assert.deepEqual(gaps('👨‍👩‍👧‍👦'),[0,25]);
    assert.deepEqual(gaps('👍🏽'),[0,8]);
    assert.equal(type.shape(spec('👨‍👩‍👧‍👦')).glyphs.length,1);
    assert.equal(type.shape(spec('👩‍💻')).glyphs[0].face,'emoji');
    const unknown=type.shape(spec('a\u{10ffff}\u0301b'));
    assert.deepEqual(unknown.missing,[{start:1,end:7}]);
    assert.deepEqual(unknown.gaps.map(g=>g.byte),[0,1,7,8]);
    assert.equal(unknown.glyphs.length,3);
    assert.ok(type.outline(unknown.glyphs[1].face,unknown.glyphs[1].id));
    const indic=type.shape(spec('नमस्ते'));
    assert.equal(indic.gaps.at(-1).x,indic.lines[0].width,'Subclusters must contribute to the enclosing grapheme');
    const hebrew=type.shape(spec('שלום'));
    assert.ok(hebrew.gaps.every((g,i)=>!i || hebrew.gaps[i-1].x>g.x));
    const mixed=type.shape(spec('aאבb'));
    assert.deepEqual(mixed.spans.map(s=>s.rtl),[false,true,true,false]);
    assert.ok(mixed.spans[1].x>mixed.spans[2].x);
    for(const text of ['السَّلَامُ','שלום','हिन्दी','é','東京','😀','🥰','👩‍💻']) {
        const result=type.shape(spec(text));
        assert.ok(result.glyphs.length);
        assert.deepEqual(result.missing,[],text);
        assert.ok(result.glyphs.every(g=>g.id>0),text);
        assert.ok(result.glyphs.some(g=>type.outline(g.face,g.id).length>0),text);
    }
    assert.ok(type.shape(spec('السَّلَامُ')).glyphs.some(g=>g.y!==0),'Positioned Arabic mark');
    const editor=type.shape(spec('1234e\u0301👩‍💻',48));
    assert.deepEqual(editor.lines.map(l=>[l.start,l.end]),[[0,4],[4,18]]);
    assert.deepEqual(editor.gaps[4],{byte:4,line:1,x:0});
    assert.equal(editor.lines[0].width,48);
    assert.equal(type.shape(spec('1234e\u0301👩‍💻',48)),editor,'Retain measurement for rendering');
    // A bidi selection can consist of disjoint visual regions.
    const rects=[];
    const draw=vectorLayer({Path2D:class {},type});
    draw({clearRect(){},fillRect(...r){rects.push(r);}},{
        items:[{kind:'glyph-band',...spec('aאבb'),start:0,end:3,x:2,y:4,leading:24,thickness:24,fill:'#123456'}]
    },[],320,200);
    assert.equal(rects.length,2);
    assert.ok(rects[0][0]+rects[0][2]<rects[1][0]);
    assert.equal(stage.resize(600,640,1).caret,0);
    const click=stage.dispatch({op:'down',x:102,y:88},2);
    assert.equal(click.caret,6,'The accent is one grapheme');
    for(const width of [600,190,390,600]){
        const reply=stage.resize(width,640,3);
        assert.equal(reply.caret,6);
        const body=reply.items.find(n=>n.text?.startsWith('Cafe'));
        assert.equal(reply.stops,type.shape(body).gaps.length);
        samples.push(reply.token);
    }
} finally {
    type.close();
    stage.close();
}
assert.throws(()=>type.measure({text:'',px:16}),/closed/);
console.log('Grapheme-safe UTF-8 stops, fallback, bidi selection, HarfBuzz marks and Foil wrapping passed');

if(process.env.TYPE_URL){
    const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE||'playwright');
    const browser=await chromium.launch({executablePath:process.env.CHROMIUM});
    try {
        const page=await browser.newPage({viewport:{width:600,height:640}});
        const errors=[];
        page.on('pageerror',e=>errors.push(e.message));
        page.setDefaultTimeout(10000);
        await page.addInitScript(()=>{
            for(const fn of ['measureText','fillText','strokeText'])
                CanvasRenderingContext2D.prototype[fn]=()=>{throw Error('Unexpected browser typography')};
            addEventListener('petafab:boot',({detail})=>{
                detail.observer={reply(op,packet){
                    if(packet.items) window.specimen={width:innerWidth,token:packet.token,caret:packet.caret};
                }};
            });
        });
        await page.goto(process.env.TYPE_URL);
        await page.waitForFunction(()=>window.specimen?.caret===0);
        await page.context().setOffline(true);
        await page.mouse.click(102,88);
        await page.waitForFunction(()=>window.specimen?.caret===6);
        assert.ok(await page.evaluate(()=>{
            const ctx=document.querySelectorAll('canvas')[1].getContext('2d');
            const dark=y=>ctx.getImageData(20,y,360,38).data.some((n,i)=>!(i%4)&&n<50);
            return [64,121,178,235,292].every(dark);
        }),'Each script produced pixels');
        for(const [i,width] of [600,190,390,600].entries()){
            await page.setViewportSize({width,height:640});
            await page.waitForFunction(w=>window.specimen?.width===w,width);
            assert.equal(await page.evaluate(()=>window.specimen.token),samples[i]);
        }
        if(process.env.GOO_SCREENSHOTS)
            await page.screenshot({path:join(process.env.GOO_SCREENSHOTS,'typography.png')});
        assert.deepEqual(errors,[]);
        console.log('Offline Chromium type, pointer and retained resize match the headless pin');
    } finally {await browser.close();}
}
if(process.env.GOO_SDL_DRIVER) {
    process.env.SDL_VIDEODRIVER='offscreen';
    const {openWindow}=await import('../petafab-engine/sdl/host.mjs');
    const win=await openWindow({program:await openPlanProgram(config),driver:process.env.GOO_SDL_DRIVER,
        width:600,height:640,assets,hidden:true});
    try {
        win.send({op:'down',x:102,y:88},2);
        assert.equal(win.stage.state.token,samples[0]);
        const ctx=win.frame(3,true).getContext('2d');
        for(const y of [64,121,178,235,292])
            assert.ok(ctx.getImageData(20,y,360,38).data.some((n,i)=>!(i%4)&&n<50));
        console.log('SDL type pixels and caret matched');
    } finally {win.close();}
}

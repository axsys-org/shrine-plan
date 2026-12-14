// Operate the real headless editor with physical input and a separate Foil prompt.
import {root,children,run,prompt} from './test-process.mjs';
import {resolve,join} from 'node:path';
import {createRequire} from 'node:module';
import {statSync,readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE||'playwright');
const engine=join(root,'extras/mounts/petafab-engine');
const site=resolve(process.env.EDITOR_SITE||join(root,'.check/petafab-editor'));
const browser=await chromium.launch({executablePath:process.env.CHROMIUM||undefined});
try {
    const studio=run(join(engine,'dev'),['--live',site,'0']);
    const [,url,grant]=await studio.until(/Serving (http:\/\/127\.0\.0\.1:\d+\/#live=\w+)\nAttach with EDEN_PEER_FILE="([^"]+)"/,120000);
    assert.equal(statSync(grant).mode&0o077,0);
    const origin=new URL(url).origin;
    assert.equal(readFileSync(grant,'utf8').split('\n')[0],new URL(url).port);
    assert.equal((await fetch(origin+'/_live/register',{method:'POST',headers:{Origin:origin}})).status,403);
    assert.equal((await fetch(origin+'/peer')).status,404);
    const pageKey=new URL(url).hash.slice('#live='.length);
    assert.equal((await fetch(origin+'/_live/register',{method:'POST',
        headers:{Origin:'http://localhost',Authorization:'Bearer '+pageKey}})).status,403);
    assert.equal((await fetch(origin+'/_live/ports',{method:'POST',
        headers:{Origin:origin,Authorization:'Bearer '+pageKey}})).status,403);
    const errors=[];
    async function openWindow() {
        const page=await browser.newPage({viewport:{width:1170,height:800}});
        page.on('pageerror',e=>errors.push(e.message));
        page.setDefaultTimeout(15000);
        const ready=page.waitForResponse(origin+'/_live/register');
        await page.goto(url);
        assert.equal((await ready).status(),200);
        assert.equal(page.url(),origin+'/');
        return page;
    }
    const page=await openWindow();
    const lower=page.frame('app').locator('#lower');
    await lower.waitFor({state:'attached'});
    await page.mouse.click(519,192);
    await page.keyboard.press('End');
    await page.keyboard.type('x');
    await page.mouse.click(405,300);
    await page.keyboard.press('Home');
    await page.keyboard.press('ArrowRight');
    await page.keyboard.press('Shift+ArrowRight');
    // Only observe the platform mirror. All reflection and mutations go through stdin.
    const selection=async()=>{
        const field=await lower.elementHandle();
        const read=async name=>(await field.getProperty(name)).jsonValue();
        return Promise.all(['value','selectionStart','selectionEnd'].map(read));
    };
    assert.deepEqual(await selection(),['answer',1,2]);
    const {repl,evaluate}=await prompt(grant);
    assert.equal(await evaluate('(add 2 3)'),'5');
    assert.match(await evaluate(':pwd'),/0x11/);
    assert.match(await evaluate('(surface/replace eden "NO CAPTURE")'),/Capture a selection first/);
    assert.deepEqual(await selection(),['answer',1,2]);
    const list=await evaluate('(surface/list 0)');
    const handle=list.match(/(#[0-9-]{8}) editor\/program/)?.[1];
    assert.ok(handle,list);
    assert.equal(await evaluate('(surface/discover eden)'),list);
    const sid=JSON.parse(await evaluate('(surface/text "session" (surface/sessions 0).at(0))'));
    const inventory=await evaluate(':ls io/repl/surfaces');
    assert.ok(inventory.includes(sid),inventory);
    assert.equal(await evaluate('(surface/number "status" (surface/request "'+sid+'" "constructor" row[json]/empty))'),'400');
    const record='(surface/registered eden "'+sid+'")';
    assert.match(await evaluate(record),/entry = "editor\/program"/);
    assert.equal(await evaluate('(surface/discover eden)'),list);
    const editor='(surface/open "editor/program")';
    const inspect=path=>'(surface/inspect '+editor+' '+path+' 0)';
    const pin=await evaluate('(surface/text "pin" '+editor+')');
    assert.equal(await evaluate(record+".pin"),pin);
    assert.match(pin,/^"[a-f0-9]{64}"$/);
    assert.equal(await evaluate(inspect('row[nat]/empty')+'.hash'),pin);
    const direct=await evaluate(inspect('row[nat]/empty')+'.parts.at(0)');
    assert.match(direct,/^"[a-f0-9]{64}"$/);
    assert.equal(await evaluate(inspect('[0]')+'.hash'),direct);
    assert.equal(await evaluate('(surface/input (surface/control '+editor+' "lower") "replace")'),'"str"');
    assert.match(await evaluate('(^ surface/selection)'),/anchor.*caret/s);
    assert.match(await evaluate('(^ surface/replace)'),/session/);
    const assertField=(shown,anchor,caret,value)=>{
        const fields=shown.replace(/\s+/g,' ');
        assert.ok(fields.includes('id = "lower" anchor = '+anchor+' caret = '+caret+' text = "'+value+'"'),shown);
    };
    const read='(surface/focused (surface/open "editor/program"))';
    const capture='(surface/capture eden "editor/program")';
    assert.match(await evaluate('(surface/actions (surface/control (surface/open "editor/program") "lower"))'),/replace/);
    assert.match(await evaluate('(surface/ids (surface/open "editor/program"))'),/lower/);
    assertField(await evaluate(read),1,2,'answer');
    assert.equal(await evaluate('(surface/selected '+read+')'),'"n"');
    assertField(await evaluate(capture),1,2,'answer');
    const ticket=await evaluate('(surface/saved eden)');
    assert.match(ticket,/id = "lower"\s+op = "replace"/);
    assert.doesNotMatch(ticket,/answer/);
    assert.equal(await evaluate('(surface/replace eden "OO")'),'200');
    assert.deepEqual(await selection(),['aOOswer',3,3]);
    assert.equal(await evaluate('(surface/replace eden "REPLAY")'),'409');
    assertField(await evaluate(capture),3,3,'aOOswer');
    await page.keyboard.press('Shift+ArrowRight');
    assert.equal(await evaluate('(surface/replace eden "STALE")'),'409');
    assert.deepEqual(await selection(),['aOOswer',3,4]);

    const second=await openWindow();
    await page.bringToFront();
    assert.equal((await evaluate('(surface/discover eden)')).match(/editor\/program/g)?.length,2);
    assert.match(await evaluate(capture),/Expected one live surface/);
    assertField(await evaluate('(surface/capture eden "'+handle+'")'),3,4,'aOOswer');
    assert.equal(await evaluate('(surface/replace eden "界")'),'200');
    assert.deepEqual(await selection(),['aOO界wer',4,4]);
    const targeted='(surface/focused (surface/resume '+record+'))';
    assertField(await evaluate(targeted),6,6,'aOO界wer');
    await page.keyboard.press('Shift+ArrowLeft');
    assertField(await evaluate(targeted),6,3,'aOO界wer');
    assert.equal(await evaluate('(surface/selected '+targeted+')'),'"界"');
    assert.equal(await second.frame('app').locator('#lower').inputValue(),'answer');
    // A close can precede delivery of the stream FIN to the preview process.
    async function disconnect(window,match) {
        await window.close();
        const end=Date.now()+10000;
        while((await evaluate('(surface/list 0)')).includes(match)){
            assert.ok(Date.now()<end,'Closed window stayed registered');
        }
    }
    await disconnect(page,handle);
    assert.equal((await evaluate('(surface/discover eden)')).match(/editor\/program/g)?.length,1);
    assert.match(await evaluate(record),/record missing/);
    assert.equal(await evaluate('(surface/replace eden "CLOSED")'),'410');
    assert.equal(await second.frame('app').locator('#lower').inputValue(),'answer');
    assert.equal(await evaluate('(surface/invoke (surface/action '+editor+' "lower" "activate") "")'),'200');
    assert.equal(await second.frame('app').locator('#lower').inputValue(),'answer');
    if(process.env.GOO_SDL_DRIVER) {
        await disconnect(second,"editor/program");
        const native=run(process.execPath,[join(engine,'sdl/run.mjs'),site,'--driver',process.env.GOO_SDL_DRIVER],
            {SDL_VIDEODRIVER:'offscreen',PETAFAB_LIVE:url});
        const [backend]=await native.until(/Paired SDL window editor\/program/);
        console.log('SDL offscreen',backend.trim());
        const inventory=await evaluate('(surface/discover eden)');
        assert.equal(inventory.match(/editor\/program/g)?.length,1);
        assert.equal(await evaluate('(surface/invoke (surface/action '+editor+' "lower" "activate") "")'),'200');
        assert.match(await evaluate(capture),/id = "lower"/);
        assert.equal(await evaluate('(surface/replace eden "Ω")'),'200');
        assert.match(await evaluate(read),/Ω/);
        assert.equal(await evaluate('(surface/replace eden "REPLAY")'),'409');
        await studio.stop();
        await native.until(/Detached SDL window editor\/program/);
        assert.equal(native.child.exitCode,null);
    }
    assert.deepEqual(errors,[]);
    repl.child.stdin.end();
    assert.deepEqual(await Promise.race([repl.ended,new Promise((_,reject)=>setTimeout(()=>reject(Error('EOF did not shut down')),5000).unref())]),[0,null]);
} finally {
    await browser.close();
    for(const stop of children.reverse()) await stop();
}

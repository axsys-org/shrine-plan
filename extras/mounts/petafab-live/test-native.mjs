// Run the actual native driver and Eden REPL on a private Wayland seat.
import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {once} from 'node:events';
import {mkdtempSync,readdirSync,rmSync,writeFileSync} from 'node:fs';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {setTimeout as sleep} from 'node:timers/promises';
import {openPeer} from './peer.mjs';
import {children,prompt,run} from './test-process.mjs';

const dir=mkdtempSync(join(tmpdir(),'goo-live-'));
const grant=join(dir,'peer');
const server=createServer();
const env={XDG_RUNTIME_DIR:dir,WLR_BACKENDS:'headless',WLR_HEADLESS_OUTPUTS:'1',
    SDL_VIDEO_DRIVER:'wayland',DBUS_SESSION_BUS_ADDRESS:'unix:path='+dir+'/bus',
    DISPLAY:undefined,WAYLAND_DISPLAY:undefined,SWAYSOCK:undefined,AT_SPI_BUS_ADDRESS:undefined};
async function waitFor(process,check){
    for(let i=0;i<100;++i){
        if(process.child.exitCode!==null||process.child.signalCode) throw Error('Test window exited');
        if(await check()) return;
        await sleep(100);
    }
    throw Error('Native window did not become ready');
}
try {
    const config=join(dir,'config');
    writeFileSync(config,'xwayland disable\nswaybg_command -\noutput HEADLESS-1 mode --custom 1000x900@240Hz\n');
    const seat=run('sway',['-c',config],env);
    await waitFor(seat,()=>{
        const files=readdirSync(dir);
        env.WAYLAND_DISPLAY=files.find(name=>/^wayland-\d+$/.test(name));
        const socket=files.find(name=>name.startsWith('sway-ipc.')&&name.endsWith('.sock'));
        if(socket) env.SWAYSOCK=join(dir,socket);
        return env.WAYLAND_DISPLAY&&env.SWAYSOCK;
    });
    const device=(exe,...args)=>execFileSync(exe,args,{env:{...process.env,...env}});
    const key=(...args)=>device('wtype','-s','100',...args,'-s','100');
    server.listen(0,'127.0.0.1');
    await once(server,'listening');
    const port=server.address().port;
    const peer=await openPeer(grant,port);
    server.on('request',peer.handle);
    const live={...env,PETAFAB_LIVE:'http://127.0.0.1:'+port+'/'+peer.fragment};
    const {evaluate}=await prompt(grant);
    async function open(name,args,entry){
        const app=run('extras/mounts/goo/bin/petafab-'+name,[...args,'--fullscreen'],live);
        await waitFor(app,async()=>(await evaluate('(surface/discover eden)')).includes(entry));
        return app;
    }
    const gallery=await open('gallery',['--page','base/input'],'goo_stage/program');
    const stage='(surface/open "goo_stage/program")';
    const capture='(surface/capture eden "goo_stage/program")';
    const pin=await evaluate('(surface/text "pin" '+stage+')');
    assert.match(pin,/[0-9a-f]{64}/);
    assert.equal(await evaluate('(surface/inspect '+stage+' row[nat]/empty 0).hash'),pin);
    assert.equal(await evaluate('(surface/invoke (surface/action '+stage+' "base-form/input" "focus") "")'),'200');
    key('-k','Home','-M','shift','-k','Right','-k','Right','-m','shift');
    await evaluate(capture);
    assert.equal(await evaluate('(surface/selected (surface/focused '+stage+'))'),'"He"');
    assert.equal(await evaluate('(surface/replace eden "Ω")'),'200');
    assert.equal(await evaluate('(surface/replace eden "replay")'),'409');
    await evaluate(capture);
    key('-k','Right');
    assert.equal(await evaluate('(surface/replace eden "stale")'),'409');
    // Force a new projection. The typed draft must survive the Foil round trip.
    device('swaymsg','output HEADLESS-1 mode --custom 950x860@240Hz');
    await waitFor(gallery,async()=>(await evaluate('(surface/number "width" '+stage+')'))==='950');
    assert.match(await evaluate('(surface/focused '+stage+')'),/Ωllo Foil/);
    const invoke=(id,op,value='')=>evaluate('(surface/invoke (surface/action '+stage+' "'+id+'" "'+op+'") "'+value+'")');
    assert.equal(await invoke('catalog/back','activate'),'200');
    assert.equal(await invoke('catalog/search','input','input'),'200');
    assert.equal(await invoke('catalog/go/base/input','activate'),'200');
    assert.equal(await evaluate('(surface/text "value" (surface/control '+stage+' "base-form/input"))'),'"Ωllo Foil"');
    const visit=async slug=>{
        assert.equal(await invoke('catalog/back','activate'),'200');
        assert.equal(await invoke('catalog/search','input',slug),'200');
        assert.equal(await invoke('catalog/go/'+slug,'activate'),'200');
    };
    const control=id=>'(surface/control '+stage+' "'+id+'")';
    const parts=id=>'(surface/parts '+control(id)+')';
    assert.equal(await evaluate(parts('base-form/input')+'.at(0).name'),'"label"');
    await visit('files');
    const all='component-choice/checkbox/all-files';
    assert.equal(await evaluate('(surface/input '+control(all)+' "input")'),'"bool"');
    assert.equal(await evaluate(parts(all)+'.len'),'4');
    const tool='catalog/paint/';
    assert.equal(await invoke('catalog/inspect','activate'),'200');
    assert.equal(await invoke('pick/source/'+all+'/indicator','activate'),'200');
    assert.equal(await invoke(tool+'color/#5856d6','activate'),'200');
    assert.equal(await invoke(tool+'apply','activate'),'200');
    assert.equal(await evaluate('(surface/text "value" '+control(all)+')'),'"mixed"');
    assert.equal(await invoke('catalog/inspect','activate'),'200');
    assert.equal(await evaluate('(surface/text "value" '+control(tool+'hex')+')'),'"#5856d6"');
    assert.equal(await invoke(tool+'reset','activate'),'200');
    assert.equal(await invoke(all,'input','mixed'),'400');
    assert.equal(await invoke(all,'input','false'),'200');
    assert.equal(await evaluate('(surface/text "value" '+control(all)+')'),'"false"');
    assert.equal(await evaluate(parts(all)+'.len'),'3');
    await visit('base/virtual-list');
    const rail='virtual-list/rail';
    assert.equal(await evaluate('(surface/input '+control(rail)+' "input")'),'"nat"');
    assert.equal(await invoke(rail,'input','-1'),'400');
    assert.equal(await invoke(rail,'input','3199810'),'200');
    assert.match(await evaluate(parts(rail)),/customer\/99999\/label/);
    await visit('studio');
    const height=()=>evaluate('(surface/text "value" '+control('studio/height')+')');
    const positions=()=>evaluate('(surface/explain '+stage+' "/gov/sculpt/positions").revision');
    await waitFor(gallery,async()=>/^"[1-9]\d*"$/.test(await height()));
    const original=await height(), before=await positions();
    assert.match(before,/^\d+$/);
    assert.equal(await invoke('studio/radius','input','65'),'400');
    assert.equal(await invoke('studio/radius','input','64'),'200');
    assert.equal(await invoke('studio/clay','activate'),'200');
    assert.equal(await positions(),before);
    assert.equal(await invoke('studio/height','input','769'),'400');
    assert.equal(await invoke('studio/height','input','371'),'200');
    assert.equal(await height(),'"371"');
    assert.ok(Number(await positions())>Number(before));
    assert.equal(await invoke('studio/undo','activate'),'200');
    assert.equal(await height(),original);
    device('swaymsg','[title="Goobase"] kill');
    await gallery.ended;

    if(process.env.GOO_WORKSPACE_URL){
        const url=new URL(process.env.GOO_WORKSPACE_URL);
        url.search='?rows=100000&start=50000';
        await open('workspace',[url.href],'goo_stage/workspace');
        const workspace='(surface/open "goo_stage/workspace")';
        const focus='(surface/action '+workspace+' (surface/ids '+workspace+').at(0) "focus")';
        assert.equal(await evaluate('(surface/invoke '+focus+' "")'),'200');
        key('-M','ctrl','-k','a','-m','ctrl');
        await evaluate('(surface/capture eden "goo_stage/workspace")');
        assert.equal(await evaluate('(surface/selected (surface/focused '+workspace+'))'),'"Row 50001"');
        assert.equal(await evaluate('(surface/replace eden "Edited via Foil")'),'200');
        await evaluate('(surface/capture eden "goo_stage/workspace")');
        key('-k','Page_Down');
        assert.equal(await evaluate('(surface/replace eden "stale")'),'409');
        key('-k','Page_Up');
        assert.match(await evaluate('(surface/focused '+workspace+')'),/Edited via Foil/);
    }
} finally {
    for(const stop of children.reverse()) await stop();
    server.close();
    server.closeAllConnections();
    rmSync(dir,{recursive:true,force:true});
}

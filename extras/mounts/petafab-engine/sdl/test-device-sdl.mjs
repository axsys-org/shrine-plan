// Requires SDL_VIDEODRIVER=offscreen and a built Node device adapter.
import assert from 'node:assert/strict';
import {openWindow} from './host.mjs';
const events=[];
const program={
    call(token,op,x,y,key) {
        if(op==='manifest') return '{"engine":1,"inlinePlates":true,"title":"SDL input"}';
        events.push([op,key]);
        return JSON.stringify({token:'ok',items:[{kind:'group',x:0,y:0,w:20,h:20,fill:'#1099ee'}],textInput:op==='stop'?false:{
            value:'A猫B',anchor:4,caret:1,x:20,y:35,w:2,h:20
        }});
    },
    close(){}
};
const win=await openWindow({program,driver:process.argv[2],width:420,height:800,hidden:true});
try {
    assert.ok(win.backend && win.backend!=='gles3');
    const frame=win.frame(1,true).getContext('2d');
    assert.deepEqual([...frame.getImageData(2,2,1,1).data],[16,153,238,255]);
    const edit=key=>win.send({op:'compositionupdate',key});
    edit('中');
    edit('中文');
    win.send({op:'beforeinput',key:'中文'});
    edit('β');
    edit('');
    win.send({op:'key',key:'a'});
    win.send({op:'beforeinput',key:'a'});
    assert.deepEqual(events.slice(1),[
        ['compositionstart',''],['compositionupdate','中'],['compositionupdate','中文'],
        ['compositionend',''],['beforeinput','中文'],
        ['compositionstart',''],['compositionupdate','β'],['compositionend',''],['beforeinput','a']
    ]);
    win.send({op:'suspend'});
    assert.ok(win.suspended);
    win.frame();
    assert.equal(win.stats.frames,1);
    win.send({op:'resume'});
    win.frame();
    assert.deepEqual(win.stats,{frames:2,uploads:2});
    win.send({op:'stop'});
    win.send({op:'beforeinput',key:'stale'});
    assert.deepEqual(events.at(-1),['stop','']);
    console.log(win.backend,'SDL readback, preedit, single commit, suspension and redraw passed');
} finally {win.close();}

import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {join} from 'node:path';
import {openPlanProgram} from '../goo/wasm/plan.mjs';
import {openWindow} from '../petafab-engine/sdl/host.mjs';
const [site,driver]=process.argv.slice(2);
const assets=join(site,'assets');
const config={pin:await readFile(join(site,'site.pin.json')),wasm:await readFile(join(site,'wisp.wasm'))};
// A failed shader build must release the partial window before a retry.
const broken={
    call:()=>JSON.stringify({engine:1,title:'Bad shader',fragment:'invalid shader'}),
    close(){this.closed=true;}
};
await assert.rejects(openWindow({program:broken,driver,assets,hidden:true}),/error|syntax|invalid/i);
assert.ok(broken.closed);
for(const [width,height] of [[1280,800],[390,844]]) {
    const program=await openPlanProgram(config);
    const win=await openWindow({program,driver,assets,width,height,hidden:true,reduced:true});
    const {stage,send,frame}=win;
    const tap=id=>{
        const k=stage.state.controls.find(k=>k.id===id);
        assert.ok(k,id);
        const point={x:k.x+k.w/2,y:k.y+k.h/2,device:'touch',pointer:1};
        send({...point,op:'down'},10);
        send({...point,op:'up'},11);
    };
    try {
        const image=frame(1,true);
        const rgba=image.getContext('2d').getImageData(0,0,width,height).data;
        let orange=0,white=0;
        for(let i=0;i<rgba.length;i+=4) {
            if(rgba[i]>180 && rgba[i+2]<110) orange++;
            if(rgba[i]>230 && rgba[i+1]>230 && rgba[i+2]>230) white++;
        }
        assert.ok(orange>2000 && white>400,JSON.stringify({orange,white}));
        send({op:'move',x:150,y:200},2);frame(2);
        assert.deepEqual(win.stats,{frames:2,uploads:1});
        if(width<600) tap('menu');
        tap('guide');tap('card1');frame(11);
        assert.equal(stage.state.panel,'detail');
        tap('visit');frame(12);assert.equal(stage.state.position,1450);
        send({op:'key',key:'End'},13);frame(13);assert.equal(stage.state.position,3000);
        tap('restart');frame(14);assert.equal(stage.state.position,0);
        console.log(width,height,win.renderer,win.stats);
    } finally {win.close();}
}

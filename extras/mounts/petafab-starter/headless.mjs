// Run the same counter pin without a browser, display or graphics backend.
import {readFile} from 'node:fs/promises';
import {resolve,join} from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {openPlanProgram} from '../goo/wasm/plan.mjs';
import {createStage} from '../petafab-engine/core.mjs';

const site=resolve(process.argv[2]??fileURLToPath(new URL('../../../.check/petafab-starter',import.meta.url)));
const stage=createStage(await openPlanProgram({
    wasm:await readFile(join(site,'wisp.wasm')),
    pin:await readFile(join(site,'site.pin.json'))
}));
try {
    stage.resize(360,640,1);
    const {bounds,actions}=stage.describe().controls[0];
    assert.deepEqual(bounds,{x:88,y:320,w:184,h:52});
    const point={device:'touch',pointer:7,x:180,y:340};
    assert.ok(!stage.dispatch({...point,op:'down',x:bounds.x+bounds.w},1).capture);
    assert.ok(stage.dispatch({...point,op:'down'},2).capture);
    stage.dispatch({...point,op:'cancel',pointer:8},2);
    stage.dispatch({...point,op:'up',pointer:8,secondary:true},3);
    assert.equal(stage.state.count,0);
    stage.dispatch({...point,op:'up'},4);
    assert.equal(stage.state.count,1);
    stage.dispatch({...point,op:'down'},5);
    stage.dispatch({op:'cancel'},6);
    stage.dispatch({...point,op:'up'},7);
    assert.equal(stage.state.count,1);
    stage.resize(640,360,8);
    assert.equal(stage.invoke(actions[0].ticket).status,409);
    const resized=stage.describe().controls[0];
    assert.deepEqual(resized.bounds,{x:228,y:180,w:184,h:52});
    assert.ok(stage.invoke(resized.actions[0].ticket,undefined,9).ok);
    stage.present({
        submit(state,plates,dirty) {
            assert.equal(state.count,2);
            assert.ok(state.items.some(item=>item.label==='2'));
            console.log(state.controls[0].label, {dirty,items:state.items.length});
        }
    },10);
} finally {
    stage.close();
}

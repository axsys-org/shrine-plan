// CPU time from stage.dispatch to a ready frame. No device, drawing or presentation.
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {join,resolve} from 'node:path';
import {pathToFileURL} from 'node:url';
import {openPlanProgram} from '../goo/wasm/plan.mjs';
import {createStage,createReflection} from '../petafab-engine/core.mjs';

const site=resolve(process.argv[2]||'.check/petafab-editor');
const {openTypography}=await import(pathToFileURL(join(site,'engine/typography.mjs')));
const program=await openPlanProgram({pin:await readFile(join(site,'site.pin.json')),wasm:await readFile(join(site,'wisp.wasm'))});
const stage=createStage(program);
let typography;
let frame=0,measurements=0;
const now=()=>Math.round(++frame*1000/240);
const dispatch=(op,key='',extra={})=>stage.dispatch({op,key,...extra},now());
const run=(label,count,test,setup)=>{
    const samples=[];
    const shapes=measurements;
    for(let i=0;i<count;i++){
        setup?.(i);
        const start=performance.now();
        test(i);
        samples.push(performance.now()-start);
    }
    samples.sort((a,b)=>a-b);
    const p=q=>Number(samples[Math.ceil(count*q)-1].toFixed(3));
    console.log(JSON.stringify({label,count,shapes:measurements-shapes,p50ms:p(.50),p95ms:p(.95),p99ms:p(.99),overBudget:samples.filter(s=>s>1000/240).length}));
};
try {
    typography=await openTypography(join(site,'assets'),stage.manifest.fontSet);
    stage.setTypography({...typography,measure(request){measurements++;return typography.measure(request);}});
    stage.resize(700,640,now());
    dispatch('activate','upper');
    const toggle=i=>i%2?dispatch('key','Backspace'):dispatch('beforeinput','x');
    for(let i=0;i<64;i++) toggle(i);
    run('wrap/unwrap',256,toggle);
    assert.equal(stage.state.controls[0].value,'x'.repeat(20));
    run('append',64,()=>dispatch('beforeinput','x'));
    assert.equal(stage.state.controls[0].value,'x'.repeat(84));
    const select=i=>dispatch('selection','upper',{x:0,y:i%20});
    const shapes=measurements;
    run('selection',256,select);
    assert.equal(measurements,shapes);
    dispatch('key','a',{ctrl:true});
    dispatch('beforeinput','שלום | عربي | 123');
    assert.ok(measurements>shapes);
    const after=measurements;
    run('bidi selection',128,select);
    assert.equal(measurements,after);
    // The same shipped pin resolves and checks permissions. Isolate the
    // inspector cost from the reducer, the transport and rendering.
    for(const size of [2,50,120]) {
        const controls=Array.from({length:size},(_,i)=>({id:'field'+i,actions:['activate','replace'],value:'draft'}));
        const surface=createReflection(stage.query,()=>({controls}),()=>true);
        run('reflect changed '+size,100,surface.describe,i=>{
            controls[0].readOnly=!(i%2);
            surface.advance();
        });
        run('reflect retained '+size,500,surface.describe,i=>{
            controls[0].value='draft'+i;
            surface.advance();
        });
        const ticket=surface.describe().controls[0].actions[0].ticket;
        assert.ok(surface.invoke(ticket).ok);
        run('check ticket '+size,200,()=>surface.invoke(ticket));
    }
    // The stage still emits all 205 rows for a complete replacement.
    const pastes=['x'.repeat(4096),'a'.repeat(4096)];
    run('paste-4096',16,i=>dispatch('beforeinput',pastes[i%2]),()=>dispatch('key','a',{ctrl:true}));
    assert.equal(stage.state.controls[0].value,pastes[1]);
} finally {typography?.close();stage.close();}

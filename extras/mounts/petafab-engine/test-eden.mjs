// Compare Eden's native Foil response with the program and runtime it publishes.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {openPlanProgram} from '../goo/wasm/plan.mjs';
import {createStage} from './core.mjs';
import {firstDifference} from './inspect.mjs';

const base=new URL('/petafab-engine/',process.argv[2]);
const manifest=JSON.parse(readFileSync(new URL('mount.json',import.meta.url)));
const assets=new Map();
for(const route of [...Object.keys(manifest.assets),base.pathname+'site.pin.json']){
    const response=await fetch(new URL(route,base));
    assert.equal(response.status,200,route);
    const mime=route.endsWith('/')?'text/html':route.endsWith('.mjs')?'application/javascript':
        route.endsWith('.wasm')?'application/wasm':route.endsWith('.json')?'application/json':'text/plain';
    assert.equal(response.headers.get('content-type')?.split(';')[0],mime,route);
    const body=await response.arrayBuffer();
    assert.ok(body.byteLength,route);
    assets.set(route.slice(base.pathname.length),body);
}
assert.match(new TextDecoder().decode(assets.get('')),/engine\/browser\/boot\.mjs/);
const pin=assets.get('site.pin.json');
const metadata=JSON.parse(new TextDecoder().decode(pin));
assert.equal(metadata.entry,'handbook/program');
assert.equal(Buffer.from(metadata.bundle,'base64').toString('base64'),metadata.bundle);
const comparison=process.argv[3]||process.env.PETAFAB_REFERENCE_PIN;
if(comparison){
    const bytes=readFileSync(comparison);
    const left=await openPlanProgram({wasm:assets.get('wisp.wasm'),pin});
    try {
        const right=await openPlanProgram({wasm:assets.get('wisp.wasm'),pin:bytes});
        try {
            const diff=firstDifference(left,right);
            assert.equal(diff,null,'Native and static closures differ: '+JSON.stringify(diff));
            assert.equal(left.entry,right.entry);
            assert.ok(metadata.bundle===JSON.parse(bytes).bundle,'Foil and native Silo bundles differ');
        } finally {right.close();}
    } finally {left.close();}
    console.log('Identical to the standalone bundle');
}
const frame=await fetch(new URL('frame.json',base));
assert.equal(frame.status,200);
const stage=createStage(await openPlanProgram({wasm:assets.get('wisp.wasm'),pin}));
try {
    const info=await fetch(new URL('surface.json',base));
    assert.equal(info.status,200);
    const root=stage.inspectPin(),parts=[];
    for(let start=0;start<root.count;start+=32) parts.push(...stage.inspectPin([],start).parts);
    assert.equal(root.hash,metadata.root);
    assert.equal(root.arity,9);
    assert.equal(stage.manifest.protocol.device.target,'str');
    assert.deepEqual(await info.json(),{pin:root.hash,parts,entry:metadata.entry,manifest:stage.manifest});
    console.log('Published Foil descriptors and',parts.length,'direct pin hashes match the WASM session');
    const initial=stage.resize(1366,800,1);
    assert.deepEqual(await frame.json(),initial);
    assert.equal(initial.controls.length,10);
    // Reflow reuses the same buffers across both width and mode changes.
    // Check the glyph span and Foil-computed width for every displayed line.
    const runs=stage.state.runs;
    for(const width of [1063,960,850,849,390,320,1366]){
        const reply=stage.resize(width,800,2);
        assert.equal(reply.runs,undefined);
        assert.equal(stage.state.runs,runs);
        const nodes=reply.plates[0];
        for(const item of nodes.filter(n=>n.kind==='instances')){
            const {offsets,indices}=runs[item.run];
            assert.equal(item.count,item.label.length);
            assert.ok(item.first+item.count<=indices.length);
            assert.equal(item.shift,offsets[item.first]*item.scale);
            assert.equal(item.w,Math.round((offsets[item.first+item.count]*item.scale-item.shift)/1000));
        }
    }
    assert.equal(stage.dispatch({op:'key',key:'ArrowRight'},3).page,1);
    assert.notEqual(stage.state.runs,runs);
    assert.equal(stage.dispatch({op:'key',key:'ArrowLeft'},4).page,0);
    assert.deepEqual(stage.state.runs,runs);
    console.log('Petafab native and WASM first frames match,',initial.items.length,'items,',assets.size,'assets, pin',metadata.root);
} finally {stage.close();}
for(const path of ['mount.json','mount.foil','bundle.foil','host.py','missing.mjs']){
    const response=await fetch(new URL(path,base));
    assert.equal(response.status,404,path);
    await response.arrayBuffer();
}

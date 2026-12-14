// Inspect the same verified closure and projected bindings that the native gallery uses.
import assert from 'node:assert/strict';
import {galleryFixture} from '../goo/wasm/gallery-fixture.mjs';
import {openGalleryRuntime} from '../goo/wasm/enki.mjs';
import {createPreparedScene} from '../goo/wasm/prepared-scene.mjs';

const assets=await galleryFixture();
const runtime=await openGalleryRuntime(assets);
const host=createPreparedScene(runtime);
try {
    host.dispatch({type:'viewport',width:1050,height:760});
    const snapshot=host.describe(),root=host.inspectPin();
    assert.equal(root.hash,JSON.parse(assets.pin).root);
    assert.equal(root.hash,snapshot.pin);
    assert.equal(root.arity,9);
    assert.ok(root.count>32);
    assert.equal(root.parts.length,32);
    assert.equal(host.inspectPin([0]).hash,root.parts[0]);
    assert.equal(host.inspectPin([32]).hash,host.inspectPin([],32).parts[0]);
    assert.deepEqual(host.inspectPin([],root.count).parts,[]);
    for(const path of [[-1],[root.count],[1.2],Array(257).fill(0)]) assert.throws(()=>host.inspectPin(path));
    assert.throws(()=>host.inspectPin([],root.count+1),/range/);
    assert.deepEqual(host.describe(),snapshot);
    assert.equal(snapshot.entry,'goo_stage/program');
    assert.equal(snapshot.protocol.device.target,'str');
    assert.equal(snapshot.protocol.device.safeTop,'nat');
    assert.equal(snapshot.protocol.device.reduced,'bool');
    assert.deepEqual(snapshot.protocol.invoke,{id:'str',op:'str',value:'str',revision:'nat'});
    assert.deepEqual(snapshot.protocol.bounds,{x:'nat',y:'nat',w:'nat',h:'nat'});
    assert.ok(!('token' in snapshot));
    const ticket=id=>host.describe().controls.find(c=>c.id===id).actions[0].ticket;
    const search=ticket('catalog/search');
    assert.equal(host.invoke({...search,op:'activate'}).status,403);
    assert.equal(host.invoke(search,'bad\0query').status,400);
    assert.ok(host.invoke(search,'checkbox').ok);
    assert.equal(host.invoke(search,'ignored').status,409);
    assert.equal(host.describe().controls.find(c=>c.id===search.id).value,'checkbox');
    const go=ticket('catalog/go/component/checkbox');
    assert.ok(host.invoke(go).ok);
    assert.equal(host.describe().page,'catalog/component/checkbox');
    assert.equal(host.invoke(go).status,409);
    assert.ok(!host.describe().controls.some(c=>c.id===go.id));
    assert.equal(host.invoke({...go,revision:host.describe().revision}).status,403);
    assert.ok(host.invoke(ticket('component-choice/checkbox/all-files')).ok);
    assert.deepEqual(host.inspectPin(),root);
} finally {runtime.close();}
assert.throws(()=>host.inspectPin(),/inspection/);
console.log('Verified Enki pin pages, Foil descriptors and live Goobase bindings');

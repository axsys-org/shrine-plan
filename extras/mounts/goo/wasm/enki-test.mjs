// Run after build-gallery: node enki-test.mjs OUTPUT_DIRECTORY/wasm [--bench]
// For the wire-codec comparison, export goo_mixed_tests/json_bridge from
// goo_app/mixed_checkbox_tests with host/export-pin and pass --json-fixture PATH.
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {join} from 'node:path';
import {mock} from 'node:test';
import {createPreparedScene,readerHit,projectReader} from './prepared-scene.mjs';
import {openPlanProgram, createGalleryInstance} from './enki.mjs';

// Transport rejects unbound IDs before they reach the Foil action.
const actions = [];
const example = {items:[
  {id:'root/allowed', action:true, bindingId:'allowed'},
  {id:'root/locked', action:true, enabled:false, bindingId:'locked'},
  {id:'label', bindingId:'allowed'},
]};
const host = createPreparedScene({prepare: (...args) => { actions.push(args); return example; }});
host.dispatch({type:'viewport', width:320, height:480});
for (const id of ['root/locked','label','allowed','missing'])
  assert.equal(host.dispatch({type:'activate', id}), example);
assert.equal(actions.length, 1);
host.dispatch({type:'input', id:'root/allowed', value:'false'});
assert.deepEqual(actions[1], [{width:320, height:480},'input','allowed','false']);
for (const invalid of [[{id:'blank',action:true}], [example.items[0],example.items[0]]]) {
  const pane = createPreparedScene({prepare: () => ({items:invalid})});
  assert.throws(() => pane.dispatch({type:'viewport'}), /input binding/);
}

const dir = process.argv[2];
if (!dir) throw new Error('Pass the directory containing the built WASM and Foil pin');
const [wasm, pin] = await Promise.all(['wisp.wasm', 'gallery.p6'].map(name => readFile(join(dir, name))));
const fixtureArg = process.argv.indexOf('--json-fixture');
if (fixtureArg >= 0) {
  const fixture = await openPlanProgram({wasm, pin:await readFile(process.argv[fixtureArg + 1])});
  try {
    for (const text of ['', '__proto__', 'a"b\\c\n\t\u0001', '木🌲']) {
      const {actual, reference} = JSON.parse(fixture.call(text));
      assert.deepEqual(actual, JSON.parse(reference));
      assert.equal(actual[text], text);
    }
    console.log('Foil JSON and host JSON agree for all seven value constructors');
  } finally {fixture.close();}
}
const instantiations = mock.method(WebAssembly, 'instantiate');
const started = performance.now();
const {frame, ...program} = await openPlanProgram({wasm, pin, display:true});
const opened = performance.now();
const {memory,pin_reused} = (await instantiations.mock.calls[0].result).exports;
const openedBytes = memory.buffer.byteLength;
try {
  const portable = JSON.parse(await readFile(join(dir,'checkbox.pin.json'),'utf8'));
  assert.equal(program.pin,portable.root);
  assert.equal(program.inspectPin().hash,portable.root);
  const a = createGalleryInstance(program);
  const b = createGalleryInstance(program);
  const layers = createGalleryInstance(program, 'layers');
  const firstAt = performance.now();
  const initial = a.view();
  const firstMs = performance.now() - firstAt;
  assert.deepEqual(initial, b.view());
  assert.equal(a.activate('all-files').state, '111');
  assert.equal(b.view().state, '100');
  assert.equal(layers.activate('Stroke').state, 'layers:110');
  assert.equal(a.set('README.md', false).state, '011');
  assert.equal(b.activate('README.md').state, '000');
  assert.equal(layers.view().controls[0].label, 'All layers');
  assert.equal(a.view().controls[0].value, 'mixed');
  // Crossing the Wisp ABI after projection would reintroduce work on each
  // wheel event. The same resident geometry must handle fractional input.
  let calls=0;
  const traced={...program,query(...args){calls++;return program.query(...args);},
    project(...args){calls++;return program.project(...args);}};
  const editor=createPreparedScene(createGalleryInstance(traced,'catalog',undefined,'base/input'));
  const size={type:'viewport',width:1000,height:900};
  const field=editor.dispatch(size).items.find(n=>n.retainValue);
  const prepared=calls;
  for(const value of ['H','Hello','Ωllo']){
    const frame=editor.dispatch({type:'input',id:field.id,value});
    assert.equal(frame.items.find(n=>n.id===field.id).value,value);
  }
  assert.equal(calls,prepared);
  assert.equal(editor.describe().controls.find(n=>n.id===field.id).value,'Ωllo');
  assert.equal(editor.dispatch({...size,width:970}).items.find(n=>n.id===field.id).value,'Ωllo');
  const projected=createPreparedScene(createGalleryInstance(traced,'catalog',undefined,'component/popover'));
  const start=projected.dispatch({type:'viewport',width:974,height:690});
  const body=start.scrollPanes.find(p=>p.id==='catalog/body');
  assert.ok(body?.maxOffset>0);
  const ready=calls;
  for(const offset of [12.5,body.maxOffset,-1,0]) {
    const frame=projected.dispatch({type:'scroll',id:body.id,offset});
    assert.equal(frame.scrollPanes[0].offset,Math.max(0,offset));
    if(offset===0) assert.deepEqual(frame.items,start.items);
  }
  assert.equal(calls,ready);
  // Native motion reuses Foil's stops. The committed paint must agree.
  for (const [page,y] of [['base/text-view',10],['base/text-selection',32]]) {
    const reader=createPreparedScene(createGalleryInstance(traced,'catalog',undefined,page));
    const {dispatch,geometry:k}=reader;
    const view=dispatch({type:'viewport',width:1000,height:900});
    const {id}=view.items.find(n=>n.textSelection);
    const drag=(phase,x)=>dispatch({type:'drag',id,phase,x,y,dx:0,dy:0});
    const highlights=frame=>frame.items.flatMap((n,i)=>n.id.endsWith('/highlight')?
        [[i,n.id,n.x,n.y,n.w,n.h,n.clip,n.fill]]:[]);
    const source=drag('begin',19);
    const item=source.items.find(n=>n.id===id);
    const point=x=>({x:item.x+x,y:item.y+y});
    const readerAnchor=readerHit(k,item,point(19));
    const before=calls;
    const preview=highlights(projectReader(k,source,item,point(104),{readerAnchor}).scene);
    assert.ok(preview.length);
    assert.equal(calls,before);
    assert.deepEqual(highlights(drag('end',104)),preview);
    assert.ok(calls>before);
  }
  assert.equal(instantiations.mock.callCount(), 1);
  const pane = createPreparedScene(a);
  const viewport = {type:'viewport', width:800, height:600};
  const firstScene = pane.dispatch(viewport);
  const hit = (scene, key) => scene.items.find(item => item.bindingId === key && item.action);
  const cargoId = hit(firstScene, 'Cargo.toml').id;
  assert.equal(pane.dispatch(viewport), firstScene);
  assert.equal(pane.dispatch({type:'focus', id:cargoId}), firstScene);
  assert.equal(pane.dispatch({type:'activate', id:cargoId+'/indicator'}), firstScene);
  const selected = pane.dispatch({type:'activate', id:cargoId});
  const changed = hit(selected, 'Cargo.toml').value;
  assert.notEqual(changed, hit(firstScene, 'Cargo.toml').value);
  const again = pane.dispatch({type:'input', id:cargoId, value:changed});
  assert.equal(hit(again, 'Cargo.toml').value, changed);
  const resized = pane.dispatch({type:'viewport', width:390, height:600});
  assert.equal(resized.width, 390);
  assert.notEqual(hit(resized, 'Cargo.toml').x, hit(again, 'Cargo.toml').x);
  assert.equal(hit(resized, 'Cargo.toml').value, changed);
  assert.equal(b.view().state, '000');
  // Both launchers pass a deep link with the first viewport.
  for(const width of [390,1200]) {
    const viewport={width,height:620};
    const slug='component/textarea';
    const direct=createGalleryInstance(program,'catalog',undefined,slug);
    assert.equal(direct.prepare(viewport).page,'catalog/'+slug);
    assert.ok(direct.prepare(viewport,'activate','catalog/back').items.some(n=>n.id==='catalog/go/'+slug));
  }
  // Two host iterators keep the original export even after an async route change.
  {
    const runtime=createGalleryInstance(program,'catalog');
    const viewport={width:1620,height:760};
    const render=(op,id,value='')=>runtime.prepare(viewport,op,id,value);
    const initialStocks=render('activate','catalog/go/component/data-table');
    const exportBinding=initialStocks.items.find(n=>n.id==='component/data-table/export').bindingId;
    const request=render('activate',exportBinding).saveFile;
    const chunks=runtime.fileChunks(request.binding,request.chunks);
    const expected=runtime.fileChunks(request.binding,request.chunks);
    const first=expected.next().value, second=expected.next().value;
    assert.notEqual(first,second);
    assert.equal(chunks.next().value,first);
    render('activate','catalog/go/component/input');
    await new Promise(resolve=>setImmediate(resolve));
    assert.equal(chunks.next().value,second);
    assert.equal(runtime.prepare(viewport).page,'catalog/component/input');
    chunks.return();
    expected.return();
  }
  if (process.argv.includes('--bench')) {
    const times = [];
    const warmBytes = memory.buffer.byteLength;
    for (let i = 0; i < 4096; i++) {
      const checked = Boolean(i % 2);
      const start = performance.now();
      const updated = a.set('Cargo.toml', checked);
      times.push(performance.now() - start);
      assert.equal(updated.controls[2].value, String(checked));
    }
    times.sort((x, y) => x - y);
    const frames = [];
    for (let i = 0; i < 64; i++) {
      const start = performance.now();
      const next = pane.dispatch({type:'input', id:cargoId, value:String(Boolean(i % 2))});
      frames.push(performance.now() - start);
      assert.equal(hit(next, 'Cargo.toml').value, String(Boolean(i % 2)));
    }
    frames.sort((x, y) => x - y);
    assert.equal(b.view().state, '000');
    assert.equal(layers.view().state, 'layers:110');
    console.log(JSON.stringify({calls: times.length, openMs: opened - started, firstMs,
      modelP50Ms: times[2047], modelP95Ms: times[3891],
      preparedFrames: frames.length, preparedP50Ms: frames[31], preparedP95Ms: frames[60], openedBytes, warmBytes,
      finalBytes: memory.buffer.byteLength, wasmInstances: instantiations.mock.callCount()}));
  }
  // The renderer consumes offsets, while the same pin can still answer a
  // full inspection query. Reusing Wisp's reply buffer must leave old lists intact.
  const gallery = createGalleryInstance({...program, frame}, 'catalog');
  const initialList = gallery.prepare({width:1000, height:720});
  const saved = initialList.display.slice();
  assert.ok(saved.length && initialList.items.length);
  for (const item of initialList.items) {
    assert.ok(item.paintAt > 0 && item.paintAt % 4 === 0 && item.paintAt < saved.length);
    assert.ok(!('lines' in item) && !('fill' in item));
  }
  const filtered = gallery.prepare({width:1000, height:720},'input','catalog/search','Button');
  assert.equal(filtered.display, initialList.display);
  gallery.prepare({width:720, height:900});
  assert.deepEqual(initialList.display, saved);
  const inspection = createGalleryInstance(program,'catalog').prepare({width:1000, height:720});
  assert.ok(inspection.items.some(n=>n.lines?.length) && !inspection.display);

  // Interleave full projection calls with updates. This exercises both GC
  // roots and forces the record cache to validate across evaluator reentry.
  for (const page of ['component/chart','component/data-table']) {
    const retained=createGalleryInstance({...program,frame},'catalog',undefined,page);
    // Keep the oracle independent of both the resident step and the new
    // value decoder by taking the portable string-returning path.
    const full=createGalleryInstance({...program,query:undefined},'catalog',undefined,page);
    for (const width of [1000,1001,1000,1002,390,1000]) {
      const viewport={width,height:720};
      const originalParse=JSON.parse;
      let actual;
      try {
        JSON.parse=()=>assert.fail('Frame decoded JSON');
        actual=retained.prepare(viewport);
      } finally {JSON.parse=originalParse;}
      if (page==='component/chart' && width===1001) assert.ok(pin_reused()>0);
      if (width===390) assert.equal(pin_reused(),0);
      const expected=full.prepare(viewport);
      assert.equal(actual.items.length,expected.items.length);
      for (const [i,{paintAt,moved,...node}] of actual.items.entries()) {
        assert.ok(paintAt>0 && paintAt<actual.display.byteLength);
        for (const key of Object.keys(node))
          assert.deepEqual(node[key],expected.items[i][key],page+' '+width+' '+i+' '+key);
      }
    }
  }
} finally {
  program.close();
  mock.restoreAll();
}
assert.throws(() => program.call('', 'view', '', ''), /No open PLAN pin/);
console.log('Three independent checkbox groups share one WASM instance and one compiled Foil pin');

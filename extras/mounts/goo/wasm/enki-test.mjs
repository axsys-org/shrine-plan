// Run after build-gallery: node enki-test.mjs OUTPUT_DIRECTORY/wasm [--all] [--bench PLAN.json]
// For the wire-codec comparison, export goo_mixed_tests/json_bridge from
// goo_app/mixed_checkbox_tests with host/export-pin and pass --json-fixture PATH.
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {join} from 'node:path';
import {galleryRoutes} from './gallery-fixture.mjs';
import {mock} from 'node:test';
import {createPreparedScene,readerHit,projectReader} from './prepared-scene.mjs';
import {openPlanProgram, createGalleryInstance} from './enki.mjs';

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
const {memory,pin_reused,pin_retained} = (await instantiations.mock.calls[0].result).exports;
const openedBytes = memory.buffer.byteLength;
// Transport rejects unbound IDs before they reach the Foil action.
const actions = [];
const example = {items:[
  {id:'root/allowed', action:true, bindingId:'allowed'},
  {id:'root/locked', action:true, enabled:false, bindingId:'locked'},
  {id:'label', bindingId:'allowed'},
]};
const host = createPreparedScene({project:program.project,prepare: (...args) => { actions.push(args); return example; }});
host.dispatch({type:'viewport', width:320, height:480});
for (const id of ['root/locked','label','allowed','missing'])
  assert.equal(host.dispatch({type:'activate', id}), example);
assert.equal(actions.length, 1);
host.dispatch({type:'input', id:'root/allowed', value:'false'});
assert.deepEqual(actions[1], [{width:320, height:480},'input','allowed','false']);
for (const invalid of [[{id:'blank',action:true}], [example.items[0],example.items[0]]]) {
  const pane = createPreparedScene({project:program.project,prepare: () => ({items:invalid})});
  assert.throws(() => pane.dispatch({type:'viewport'}), /input binding/);
}

// Device samples resolve only declared Foil requests. Switching windows
// must preserve the physical source and keep the override local.
try {
  const mounted=(route)=>createPreparedScene(createGalleryInstance(program,'catalog',undefined,route),
      {platform:'web',notifications:true});
  const windowA=mounted('component/questionnaire'), windowB=mounted('component/date-picker');
  const deviceViewport={type:'viewport',width:1100,height:800};
  assert.equal(windowB.dispatch(deviceViewport).capability,undefined);
  for (const [route,slot] of [['studio','/io/geometry/indexed'],['memory','/io/actors/observe']]) {
    const view=mounted(route);
    const result=view.dispatch(deviceViewport);
    assert.equal(result.capability,undefined);
    assert.equal(result.wakeAfterMs,undefined);
    const [plan]=view.describe().capabilities;
    assert.equal(plan.status,'missing');
    assert.ok(plan.missing.includes(slot));
    assert.deepEqual(windowB.describe().capabilities,[]);
  }
  const read=(window,key)=>window.describe().devices.find(slot=>slot.slot===key);
  assert.match(read(windowB,'/io/clock/date').value,/^\d{4}-\d\d-\d\d$/);
  assert.match(read(windowB,'/io/clock/time').value,/^\d\d:\d\d:\d\d$/);
  assert.equal(read(windowB,'/io/notifications/available').value,'true');
  assert.equal(read(windowB,'/io/window/platform').value,'web');
  assert.ok(windowA.dispatch(deviceViewport).watchMotionPreference);
  const address='/io/display/reducedMotion';
  const toggle=()=>{
    windowA.dispatch({type:'activate',id:'catalog/inspect'});
    const id=read(windowA,address).control;
    const {ticket}=windowA.describe().controls.find(c=>c.id===id).actions.find(a=>a.op==='activate');
    assert.equal(windowA.invoke(ticket).ok,true);
    assert.equal(windowA.invoke(ticket).status,409);
  };
  toggle();
  windowA.dispatch({type:'motionPreference',reduced:false});
  assert.equal(read(windowA,address).value,'true');
  assert.equal(read(windowA,address).source,'false');
  assert.equal(read(windowB,address).value,'false');
  toggle();
  assert.equal(read(windowA,address).owner,'/host');
  assert.equal(read(windowA,address).value,'false');
  const exporting=mounted('component/data-table');
  exporting.dispatch({...deviceViewport,width:1620});
  assert.ok(exporting.dispatch({type:'activate',id:'component/data-table/export'}).saveFile);
  assert.equal(exporting.dispatch({type:'viewport',width:1620,height:800}).saveFile,undefined);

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
  // Probe the actual publication, including signed, fractional scroll positions.
  const {selected:overlaps,visible}=projected.geometry;
  for(let lo=0;lo<8;lo++) for(let hi=lo+1;hi<=8;hi++)
    for(let l=0;l<8;l++) for(let r=l+1;r<=8;r++)
      assert.equal(!!overlaps(lo,hi,l,r),Math.max(lo,l)<Math.min(hi,r));
  for(let y=-5;y<=10;y+=0.25)
    assert.equal(!!visible(y,4,0,2,7),y>-4 && y<9);
  const body=start.scrollPanes.find(p=>p.id==='catalog/body');
  assert.ok(body?.maxOffset>0);
  const ready=calls;
  for(const offset of [12.5,body.maxOffset,-1,0]) {
    const frame=projected.dispatch({type:'scroll',id:body.id,offset});
    assert.equal(frame.scrollPanes[0].offset,Math.max(0,offset));
    if(offset===0) assert.deepEqual(frame.items,start.items);
  }
  assert.equal(calls,ready);
  {
    const {dispatch}=createPreparedScene(createGalleryInstance({...traced,frame},'catalog',undefined,'component/message-history'));
    const pane=f=>f.scrollPanes.find(n=>n.id==='history/list');
    const anchor=f=>f.items.find(n=>n.id==='history/row/500001').y-pane(f).y;
    const initial=dispatch(size);
    const middle=pane(initial).offset;
    assert.ok(middle>2**24);
    const y=anchor(initial)-1;
    assert.equal(anchor(dispatch({type:'scroll',id:'history/list',offset:middle+1})),y);
    const narrow=dispatch({type:'activate',id:'history/reflow'});
    assert.equal(anchor(narrow),y);
    assert.ok(pane(narrow).offset>middle+1);
    const older=dispatch({type:'activate',id:'history/prepend'});
    assert.equal(anchor(older),y);
    assert.ok(pane(older).offset>pane(narrow).offset);
  }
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
  const bench=process.argv.indexOf('--bench');
  if (bench>=0) {
    const {checkbox}=JSON.parse(await readFile(process.argv[bench+1],'utf8'));
    const percentile=(values,p)=>values[Math.ceil(values.length*p)-1];
    const times = [];
    const warmBytes = memory.buffer.byteLength;
    for (const checked of checkbox.model) {
      const start = performance.now();
      const updated = a.set('Cargo.toml', checked);
      times.push(performance.now() - start);
      assert.equal(updated.controls[2].value, String(checked));
    }
    times.sort((x, y) => x - y);
    const frames = [];
    for (const checked of checkbox.frames) {
      const event={type:'input', id:cargoId, value:String(checked)};
      const start = performance.now();
      const next = pane.dispatch(event);
      frames.push(performance.now() - start);
      assert.equal(hit(next, 'Cargo.toml').value, event.value);
    }
    frames.sort((x, y) => x - y);
    assert.equal(b.view().state, '000');
    assert.equal(layers.view().state, 'layers:110');
    console.log(JSON.stringify({calls: times.length, openMs: opened - started, firstMs,
      modelP50Ms: percentile(times,.5), modelP95Ms: percentile(times,.95),
      preparedFrames: frames.length, preparedP50Ms: percentile(frames,.5), preparedP95Ms: percentile(frames,.95), openedBytes, warmBytes,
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
  assert.notEqual(filtered.display, initialList.display);
  assert.ok(filtered.items.some(n=>n.id==='catalog/go/base/button'));
  assert.ok(filtered.items.every(n=>n.paintAt>0 && n.paintAt<filtered.display.length));
  gallery.prepare({width:720, height:900});
  assert.deepEqual(initialList.display, saved);
  const inspection = createGalleryInstance(program,'catalog').prepare({width:1000, height:720});
  assert.ok(inspection.items.some(n=>n.lines?.length) && !inspection.display);

  // Inspect the current owner. Moving the caret must leave both document
  // flow and the visible window alone. Navigating away drops that scope.
  for (const [page,y] of [['base/text-view',10],['base/text-selection',32],['component/text-view',180]]) {
    const app=createGalleryInstance({...program,frame},'catalog',undefined,page);
    const {dispatch}=createPreparedScene(app);
    const view=dispatch({type:'viewport',width:1000,height:720});
    const {id}=view.items.find(n=>n.textSelection);
    const drag=(phase,x)=>dispatch({type:'drag',id,phase,x,y,dx:0,dy:0});
    drag('begin',19);
    drag('change',142);
    const deps=app.dependencies();
    assert.deepEqual(deps.filter(d=>d.updated).map(d=>d.slot),['/sys/goo/caret']);
    assert.deepEqual(deps.find(d=>d.slot==='/sys/goo/geometry').subscribers,['/sys/goo/window']);
    assert.deepEqual(deps.find(d=>d.slot==='/sys/goo/layout/height').reads,['/sys/goo/layout/width']);
    drag('end',142);
    app.prepare({width:1000,height:720},'activate','catalog/back');
    assert.deepEqual(app.dependencies(),[]);
  }
  // Flat controls and grouped cells keep their commands across a refresh. Edits
  // made by a host must never leak back into the retained template.
  {
    const app=createGalleryInstance({...program,frame},'catalog',undefined,'component/calendar');
    const size={width:1000,height:720};
    const first=app.prepare(size);
    const bytes=first.display.slice();
    const target=first.items.find(n=>n.id==='cal/single/focus');
    const keys=[...target.keys];
    target.keys.push('foreign');
    target.id='foreign';
    const second=app.prepare(size);
    assert.ok(pin_retained()>0 && pin_reused()>200);
    assert.deepEqual(second.items.find(n=>n.id==='cal/single/focus').keys,keys);
    assert.deepEqual(second.display,bytes);
    // Keep the two most recent sizes, even on the same side of the breakpoint.
    const adjacent={...size,width:size.width+1};
    const adjacentBytes=app.prepare(adjacent).display.slice();
    assert.deepEqual(app.prepare(size).display,bytes);
    assert.equal(app.dependencies('projection').path,'reused');
    app.prepare({...size,height:size.height+1});
    assert.deepEqual(app.prepare(adjacent).display,adjacentBytes);
    assert.notEqual(app.dependencies('projection').path,'reused');
    assert.deepEqual(app.prepare(size).display,bytes);
    // Returning across the sidebar restores the other layout and its
    // display spans. Editing either layout invalidates both snapshots.
    const narrow={width:709,height:720};
    const beforeEdit=app.prepare(narrow).display.slice();
    const back=app.prepare(size);
    assert.equal(app.dependencies('projection').path,'reused');
    assert.ok(pin_reused()>200);
    assert.deepEqual(back.display,bytes);
    const day='cal/single/day/0/0001-01-02';
    const picked=app.prepare(size,'activate',day,day);
    assert.ok(pin_reused()>100);
    assert.notDeepEqual(picked.display,bytes);
    assert.notDeepEqual(app.prepare(narrow).display,beforeEdit);
    assert.deepEqual(app.prepare(size).display,picked.display);
    // A different page replaces the rooted reply. The original public
    // token must rebuild identical commands and all relocated offsets.
    createGalleryInstance({...program,frame},'catalog',undefined,'button').prepare(size);
    const restored=app.prepare(size);
    assert.deepEqual(picked.display,restored.display);
    assert.deepEqual(picked.items.map(n=>n.paintAt),restored.items.map(n=>n.paintAt));
  }
  // A style override must keep the same passive scroll handler and expose
  // the resolver's current reads, including the local reset on Base pages.
  {
    const app=createGalleryInstance({...program,frame},'catalog',undefined,'component/theme');
    const darkRTL=instance=>{
      const step=(...args)=>instance.prepare({width:1001,height:720},...args);
      step();
      step('combo','component/theme/theme','open');
      step('activate','component/theme/choice/11');
      step('activate','component/theme/apply');
      step('activate','catalog/go/component/layout-direction');
      step('activate','direction/toggle');
      const pane=step('activate','catalog/go/component/data-table').items.find(n=>n.id==='component/data-table/xscroll');
      assert.equal(step('scroll',pane.bindingId,'1').items.find(n=>n.id===pane.id).offset,1);
      return step;
    };
    const step=darkRTL(app);
    const go=page=>step('activate','catalog/go/'+page);
    const view=app.dependencies('projection');
    assert.equal(view.path,'passive');
    assert.equal(view.rtl,true);
    assert.equal(view.palette,11);
    assert.deepEqual(view.style.find(d=>d.slot==='/surface/palette').reads,['/local/palette','/application/palette']);
    const palette = projection => projection.origins.find(d => d.slot === '/surface/palette');
    assert.equal(palette(view).winner, '/application/palette');
    assert.deepEqual(palette(view).waiting, ['/local/palette']);
    assert.deepEqual(palette(view).shadowed, ['/defaults/palette']);
    // Translating a mirrored viewport must keep the mounted cells. Compare
    // the warm path with Foil's absolute layout, including reversed motion.
    const oracle=createGalleryInstance({...program,query:undefined},'catalog',undefined,'component/theme');
    const reference=darkRTL(oracle);
    for (const slug of ['input','button','theme','data-table']) {
      const page='component/'+slug;
      go(page);
      reference('activate','catalog/go/'+page);
      for (const width of [1002,1001,390,391,390]) {
        const vp={width,height:720};
        const actual=app.prepare(vp);
        if (slug==='data-table' && width>=1001) assert.ok(pin_reused()>100);
        const expected=oracle.prepare(vp);
        assert.equal(actual.items.length,expected.items.length,page);
        for (const [i,{paintAt,moved,...node}] of actual.items.entries())
          for (const key of Object.keys(node))
            assert.deepEqual(node[key],expected.items[i][key],page+' '+width+' '+i+' '+key);
      }
    }
    go('base/dialog');
    const reset=app.dependencies('projection');
    assert.equal(reset.localReset,true);
    assert.equal(palette(reset).winner, '/local/palette');
    assert.deepEqual(palette(reset).shadowed, ['/application/palette','/defaults/palette']);
    assert.deepEqual(reset.style.find(d=>d.slot==='/surface/palette').reads,['/local/palette']);
  }
  // Interleave full projection calls with updates. This exercises both GC
  // roots and forces the record cache to validate across evaluator reentry.
  let pages=['component/chart','component/plot','component/data-table','live-region','journal',
    'button','component/checkbox','component/tooltip','component/input-group',
    'base/motion','base/dialog','base/alert-dialog','base/sheet','component/scrollable',
    'component/textarea','component/questionnaire','component/calendar','component/date-picker',
    'component/form','component/dialog','component/focus-trap','component/sheet','component/input',
    'component/button','component/button-group','component/tabs','component/editor-diff','component/message-scroller','component/message-history'];
  if (process.argv.includes('--all')) {
    const index=createGalleryInstance({...program,frame},'catalog');
    const routes=await galleryRoutes(index,{width:1000,height:720});
    for (const page of pages) assert.ok(routes.includes(page),'Missing regression case '+page);
    pages=routes;
  }
  // Pick a real component part. Compare full controls on both sides so
  // retained overscan cannot appear as a change to application state.
  function checkInheritedEdit(retained,page) {
    const vp={width:1220,height:1000};
    const send=(op='view',id='',value='')=>retained.prepare(vp,op,id,value);
    const click=id=>send('activate',id);
    const item=(s,id)=>s.items.find(n=>n.id===id);
    const projected=()=>program.project(retained.stage.state.token,'view','','',String(vp.width),String(vp.height)).scene;
    let original=send();
    if(page==='base/calendar') original=send('clock-date','base-form/calendar','2026-12-17');
    const source=projected();
    const state=s=>s.items.filter(n=>n.action && !n.id.startsWith('catalog/')).map(n=>[n.id,n.value,n.checked,n.enabled]);
    const values=state(source);
    const token=retained.stage.state.token;
    const open=click('catalog/inspect');
    const picks=open.items.filter(n=>n.id?.startsWith('pick/source/'));
    assert.equal(new Set(picks.map(n=>n.id)).size,picks.length,page+' unique inspector bindings');
    const pick=picks.find(n=>item(original,n.id.slice(12)));
    assert.ok(pick,page+' has a mounted receiver');
    const id=pick.id.slice(12);
    const selected=click(pick.bindingId ?? 'pick/'+id);
    const slot=selected.items.find(n=>n.id?.startsWith('catalog/slot/') && /surface|control/.test(n.label) && !n.id.endsWith('/radius'));
    assert.ok(slot,page+' inherited paint');
    click(slot.id);
    const key=slot.id.split('/').at(-1);
    const old=item(source,id)[key];
    const color=old==='#5856d6'?'#007aff':'#5856d6';
    click('catalog/paint/color/'+color);
    assert.equal(item(projected(),'variant/'+id)?.[key],color,page+' preview '+id);
    click('catalog/paint/apply');
    const applied=projected();
    assert.equal(item(applied,id)?.[key],color,page+' applied '+id);
    assert.deepEqual(state(applied),values,page+' state');
    click('catalog/inspect');
    click('catalog/paint/unset');
    const restored=projected();
    assert.equal(item(restored,id)?.[key],old,page+' restore '+id);
    assert.deepEqual(state(restored),values,page+' restored state');
    assert.equal(retained.stage.state.token,token,page+' exact state after revert');
    const tool='catalog/paint/';
    const model=key=>{
      click('catalog/inspect');
      click(tool+'model');
      const slot=tool+'model/gov/goo/models/'+key;
      const scene=click(slot);
      assert.ok(item(scene,slot),page+' mounted model slot '+key);
      return scene;
    };
    const resizeOverride=()=>{
      let captured=retained.stage.state.token;
      for(const width of [1001,1002,vp.width]){
        const view=retained.prepare({...vp,width});
        // A first view can expand an implicit default inside the fork.
        const {state:next,scene:oracle}=program.project(captured,'view','','',String(width),String(vp.height));
        assert.equal(retained.stage.state.token,next,page+' preserved base and overrides');
        captured=next;
        const byId=new Map(view.items.map(n=>[n.id,n]));
        for(const n of oracle.items.filter(n=>n.action)){
          const actual=byId.get(n.id);
          assert.ok(actual,page+' missing '+n.id);
          for(const k of ['x','y','w','h','value','checked'])
            if(k in actual) assert.deepEqual(actual[k],n[k],page+' '+n.id+' '+k);
        }
      }
    };
    model('state');
    click(tool+'apply');
    if(page==='component/data-table'||page==='base/editor') resizeOverride();
    if(page==='base/editor'){
      send('input','base-form/editor','forked draft');
      assert.equal(item(projected(),'base-form/editor').value,'forked draft');
    }
    model('state');
    click(tool+'unset');
    assert.equal(retained.stage.state.token,token,page+' model revert');
    model('enabled');
    click(tool+'toggle');
    click(tool+'apply');
    assert.deepEqual(state(projected()),[],page+' disabled');
    model('enabled');
    click(tool+'unset');
    assert.equal(retained.stage.state.token,token,page+' enabled revert');
    // Observe the actual mounted controls, independently of inspector readback.
    const binding={
      'component/input':['draft','component-field/input/default','value'],
      'component/message-scroller':['draft','thread/main/input','value'],
      'component/toolbar':['filter','component/toolbar/market','value'],
      'base/getting-started':['caption','getting-started/save','label'],
    }[page];
    if(binding){
      const [field,id,key]=binding;
      model(field);
      send('input',tool+'model-input','Grove edit');
      click(tool+'apply');
      assert.equal(item(projected(),id)[key],'Grove edit',page);
      model(field);
      click(tool+'unset');
      assert.equal(retained.stage.state.token,token,page+' restore');
    }
    if(page==='component/data-table'){
      model('density');
      click(tool+'toggle');
      click(tool+'apply');
      assert.equal(item(projected(),'component/data-table/size').label,'Size: Small');
      resizeOverride();
      model('density');
      click(tool+'unset');
      assert.equal(retained.stage.state.token,token,page+' density restore');
    }
    if(page==='files'){
      const parent=()=>item(projected(),'component-choice/checkbox/all-files').value;
      model('first');
      const inspected=projected();
      const owner=item(inspected,tool+'model/owner');
      assert.match(owner.lines[0].text,/\/first.*\/mixed$/);
      assert.equal(inspected.contentViewport.y,item(inspected,tool+'model/bar').h);
      assert.ok(item(inspected,'title').y>=inspected.contentViewport.y);
      click(tool+'toggle');
      click(tool+'apply');
      resizeOverride();
      assert.equal(parent(),'false');
      send('input','Cargo.toml','true');
      const child=name=>item(projected(),'component-choice/checkbox/'+name).value;
      assert.equal(child('Cargo.toml'),'true');
      assert.equal(child('README.md'),'false');
      model('first');
      click(tool+'unset');
      assert.equal(parent(),'mixed');
      assert.equal(child('Cargo.toml'),'true');
      assert.equal(child('README.md'),'true');
    }
    if(page==='effects'){
      model('angle');
      send('input',tool+'model-input','17');
      click(tool+'apply');
      model('depth');
      send('input',tool+'model-input','27');
      click(tool+'apply');
      resizeOverride();
      assert.equal(item(projected(),'fx/depth').value,'27');
      model('depth');
      click(tool+'unset');
      assert.equal(item(projected(),'fx/angle').value,'17');
      model('angle');
      click(tool+'unset');
      assert.equal(retained.stage.state.token,token,page+' inherited material revert');
    }
  }
  for (const page of pages) {
    const retained=createGalleryInstance({...program,frame},'catalog',undefined,page);
    // Keep the oracle independent of both the resident step and the new
    // value decoder by taking the portable string-returning path.
    const full=createGalleryInstance({...program,query:undefined},'catalog',undefined,page);
    let revision;
    for (const [width,height] of [[1000,720],[1000,721],[1001,720],[1002,720],[1003,720],
                                  [1002,720],[1001,720],[1000,720],[390,720],[391,720],[1000,720],
                                  [709,720],[710,720],[709,720],[710,720],[320,900]]) {
      const viewport={width,height};
      const originalParse=JSON.parse;
      let actual;
      try {
        JSON.parse=()=>assert.fail('Frame decoded JSON');
        actual=retained.prepare(viewport);
      } finally {JSON.parse=originalParse;}
      assert.ok(retained.dependencies().length, page);
      // The capped controls are ordinary groups, without a shared clip.
      // A height change leaves them in place. On a horizontal move at
      // least the stationary headings should keep their host templates.
      if (page==='component/input-group') {
        if (height===721) assert.ok(pin_reused()>200);
        if (width===1002) assert.ok(pin_reused()>0);
        if (width===391) {
          // The field width must change even while the paint row is retained.
          const search=actual.items.find(n=>n.id==='component-input-group/search');
          assert.ok(search.moved && pin_reused()>0);
        }
      }
      if (page==='component/message-scroller') {
        // A mobile step reflows the conversation while the other panes
        // keep their lines. A centered desktop pane can reuse both.
        const moved=pane=>actual.items.some(n=>n.pane===pane && n.moved);
        if (width===391) assert.ok(moved('thread/stream/scroll'));
        if (width===1002) assert.ok(moved('thread/main/scroll'));
      }
      if (page==='component/settings' && height===721) {
        const deps=retained.dependencies();
        for (const part of ['toolbar','navigation']) {
          const entry=deps.find(d=>d.slot==='/gov/goo/settings/'+part);
          assert.equal(entry?.updated,false,part);
        }
      }
      if (page==='component/button' && width===1002) {
        assert.ok(actual.items.some(n=>n.id==='component/button/press' && n.moved));
      }
      if (page==='component/data-table' && width===1002) {
        assert.ok(pin_reused()>100);
      }
      if (page==='component/calendar' && width===1002) {
        const cells=retained.dependencies().filter(d=>d.slot.endsWith('/days'));
        assert.equal(cells.length,3);
        assert.ok(cells.every(c=>!c.updated));
        assert.ok(pin_reused()>200);
      }
      if ((page==='component/chart' || page==='component/plot') && width>=1000) {
        const deps=retained.dependencies();
        const geometry=deps.find(d=>d.slot==='/sys/goo/geometry');
        if (revision!==undefined) {
          assert.equal(geometry.revision,revision);
          assert.ok(pin_reused()>0);
          const transform=deps.find(d=>d.slot==='/sys/goo/transform');
          if (width===1003) assert.equal(transform.updated,false);
          if (width===1002) assert.deepEqual(transform.changed,
            deps.find(d=>d.slot==='/sys/goo/layout/width').updated ? ['/sys/goo/layout/width'] : []);
        }
        revision=geometry.revision;
      }
      if (width===390) {
        revision=undefined;
        assert.equal(pin_reused(),0);
      }
      const expected=full.prepare(viewport);
      // Settings prepares overscan for subsequent scrolls. Compare visible
      // controls against the cold projection, which omits the extra rows.
      let items=actual.items;
      if (page==='component/settings') {
        const pane=items.find(n=>n.id==='component/settings/scroll');
        items=items.filter(n=>{
          const r=n.scrollClip??n;
          return n.pane!==pane.id || (r.y<pane.y+pane.h && r.y+r.h>pane.y);
        }).map(n=>{
          if (n!==pane) return n;
          const {preparedFrom,preparedTo,...visible}=n;
          return visible;
        });
      }
      assert.equal(items.length,expected.items.length,page+' '+width+'x'+height);
      for (const [i,{paintAt,moved,...node}] of items.entries()) {
        assert.ok(paintAt>0 && paintAt<actual.display.byteLength);
        for (const key of Object.keys(node))
          assert.deepEqual(node[key],expected.items[i][key],page+' '+width+' '+i+' '+key);
      }
    }
    // Compare one device batch against answering each declared read in order.
    const values={'clock-date':'2024-02-29','clock-time':'23:59:59',platform:'web','notification-capability':'true'};
    let request=full.stage.state.capability;
    if(Object.hasOwn(values,request?.kind)) {
      const viewport={width:320,height:900};
      const answered=new Set();
      while(request) {
        const {kind,binding}=request;
        assert.ok(Object.hasOwn(values,kind)&&!answered.has(kind),page+' '+kind);
        answered.add(kind);
        request=full.prepare(viewport,kind,binding,values[kind]).capability;
      }
      const batch=retained.prepare(viewport,'device','','web|true|2024-02-29T23:59:59|false');
      assert.equal(batch.capability,undefined,page+' settled');
      assert.equal(retained.stage.state.token,full.stage.state.token,page+' device state');
      assert.equal(retained.prepare(viewport).capability,undefined,page+' no replay');
    }
    if (process.argv.includes('--all')) checkInheritedEdit(retained,page);
  }
  console.log(pages.length, 'mounted stories match full Foil projection');
} finally {
  program.close();
  mock.restoreAll();
}
assert.throws(() => program.call('', 'view', '', ''), /No open PLAN pin/);
console.log('Three independent checkbox groups share one WASM instance and one compiled Foil pin');

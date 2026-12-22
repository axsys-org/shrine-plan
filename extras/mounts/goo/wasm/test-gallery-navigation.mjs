import assert from 'node:assert/strict';
import {openGalleryRuntime} from './enki.mjs';
import {createPreparedScene} from './prepared-scene.mjs';
import {galleryFixture} from './gallery-fixture.mjs';

const runtime=await openGalleryRuntime(await galleryFixture());
try {
    const app=createPreparedScene(runtime);
    let scene;
    const send=(type,id,extra={})=>(scene=app.dispatch({type,id,...extra}));
    const find=id=>scene.items.find(n=>n.id===id);
    const click=id=>{assert.ok(find(id)?.action,'Unavailable '+id);return send('activate',id);};
    const list=()=>scene.items.filter(n=>n.action && n.id.startsWith('catalog/go/')).map(n=>n.id);
    const visit=slug=>{
        if (scene.page!=='catalog') click('catalog/back');
        send('input','catalog/search',{value:slug});
        click('catalog/go/'+slug);
        if (scene.watchMotionPreference) send('motionPreference','',{reduced:true});
    };
    const scroll=(id,offset)=>send('scroll',id,{offset});
    const vp=(width,height)=>send('viewport','',{width,height});
    vp(1200,858);
    let pageNo=0;
    while (find('catalog/list/'+(pageNo+1))) click('catalog/list/'+(++pageNo));
    const lastPane=scene.scrollPanes.find(p=>p.id==='catalog/index-scroll');
    assert.equal(lastPane.offset,lastPane.maxOffset);
    scroll(lastPane.id,lastPane.offset-20);
    assert.equal(scene.scrollPanes.find(p=>p.id===lastPane.id).offset,lastPane.offset-20);
    click('catalog/family/all');
    const initial=list();
    scroll('catalog/index-scroll',135);
    const scrolled=list();
    assert.notDeepEqual(scrolled,initial);
    click(scrolled[1]);
    click('catalog/back');
    assert.deepEqual(list(),scrolled);
    click('catalog/family/Overlays');
    assert.ok(list().includes('catalog/go/component/dialog'));
    assert.ok(!list().includes('catalog/go/base/table'));
    click('catalog/family/all');
    // Host events must reach the prepared binding, including nested modal
    // scope. Model transitions and projected geometry live in styled_tests.
    visit('component/dialog');
    click('component/dialog/open/basic');
    send('input','component/dialog/name',{value:'Ada'});
    click('component/dialog/other');
    send('input','component/dialog/name',{value:'out of scope'});
    click('component/dialog/close');
    assert.equal(find('component/dialog/name').value,'Ada');
    click('component/dialog/confirm');
    visit('component/resizable');
    const divider='resize/columns/0/handle';
    const start=find(divider).x;
    send('drag',divider,{phase:'begin',dx:0,dy:0});
    send('drag',divider,{phase:'move',dx:37,dy:0});
    assert.equal(find(divider).x,start+37);
    send('drag',divider,{phase:'end',dx:37,dy:0});
    visit('component/scrollable');
    const pane=scene.scrollPanes.find(p=>p.maxOffset && p.id!=='catalog/body' && !p.horizontal);
    assert.ok(pane);
    scroll(pane.id,850);
    assert.equal(scene.scrollPanes.find(p=>p.id===pane.id).offset,850);

    click('catalog/back');
    vp(390,844);
    send('input','catalog/search',{value:''});
    click('catalog/topics');
    click('catalog/family/Text');
    assert.ok(list().includes('catalog/go/component/diff') || list().includes('catalog/go/base/editor'));
    click('catalog/family/all');
    console.log('Desktop and phone categories, wheel, Back, modal scope, drag and clipped scrolling passed.');
} finally { runtime.close(); }

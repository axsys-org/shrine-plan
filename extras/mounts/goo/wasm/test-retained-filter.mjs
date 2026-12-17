// Compare every visible hit record, line, scroll extent and navigation action
// with a fresh full Foil view. The direct call bypasses the retained projection.
import assert from 'node:assert/strict';
import {openPlanProgram,createGalleryInstance} from './enki.mjs';
import {galleryFixture} from './gallery-fixture.mjs';

const program=await openPlanProgram({...await galleryFixture(),display:true,observer:{}});
let cases=0,calls=0;
const traced={...program,
    frame(...args){calls++;return program.frame(...args);}
};
try {
    for (let [width,height] of [[1000,720],[390,844],[720,560]]) {
        const app=createGalleryInstance(traced,'catalog');
        let token='';
        function compare(op,id='',value='') {
            const result=program.project(token,op,id,value,String(width),String(height));
            token=result.state;
            const before=calls;
            const actual=app.prepare({width,height},op,id,value);
            const event=JSON.stringify({op,id,value,width,height});
            assert.equal(calls,before+1,'One Foil transition per event '+event);
            assert.equal(app.stage.state.token,token,event);
            assert.equal(actual.page,result.scene.page,event);
            if (actual.page==='catalog') {
                const {display,items,...fields}=actual;
                assert.ok(display.byteLength>0);
                assert.deepEqual({...fields,items:items.map(({paintAt,...n})=>n)},result.scene,event);
            }
            cases++;
            return actual;
        }
        compare('open-catalog');
        for (const family of ['all','Base','Styled','Text','Examples']) {
            compare('activate','catalog/family/'+family);
            for (const q of ['a','no such result','COMPONENT/','text view','a','☀','base\n','']) compare('input','catalog/search',q);
            compare('input','catalog/search','a');
            compare('key','catalog/search','Return');
            compare('activate','catalog/back');
        }
        compare('activate','catalog/topics');
        compare('activate','catalog/family/Overlays');
        compare('input','catalog/search','absent query');
        compare('key','catalog/search','Return');
        compare('key','catalog/search','Escape');
        compare('activate','catalog/family/all');
        compare('input','catalog/search','e');
        // Partial trailing rows, a page boundary, last-page clamp, and
        // ordered search + scroll before an activation and Back.
        let visible;
        for(const y of [1,55,56,112,305,560,925,99999,113]) {
            visible=compare('scroll','catalog/index-scroll',String(y));
        }
        for (width of [709,710,390,1000]) visible=compare('view');
        compare('activate',visible.items.find(n=>n.action && n.id.startsWith('catalog/go/')).id);
        compare('activate','catalog/back');
        compare('input','catalog/search','Button');
        compare('activate','catalog/go/base/button');
        compare('activate','catalog/back');
        compare('input','catalog/search','layer');
        compare('input','catalog/search','');
        compare('activate','catalog/list/1');
        compare('input','catalog/search','component/avatar');
        compare('key','catalog/search','Escape');
    }
    console.log(cases+' retained Foil transitions matched full Foil, one resident frame per event');
} finally {program.close();}

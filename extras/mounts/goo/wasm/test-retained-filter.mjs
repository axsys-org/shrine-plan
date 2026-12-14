// Compare every visible hit record, line, scroll extent and navigation action
// with a fresh full Foil view. The direct call bypasses the retained projection.
import assert from 'node:assert/strict';
import {openPlanProgram,createGalleryInstance} from './enki.mjs';
import {galleryFixture} from './gallery-fixture.mjs';

const program=await openPlanProgram(await galleryFixture());
let cases=0,calls=0,retained=0;
const traced={...program,
    call(...args){calls++;return program.call(...args);},
    project(...args){calls++;return program.project(...args);}
};
try {
    for (const [width,height] of [[1000,720],[390,844],[720,560]]) {
        const app=createGalleryInstance(traced,'catalog');
        let token='';
        function compare(op,id='',value='') {
            const result=JSON.parse(program.project(token,op,id,value,String(width),String(height)));
            token=result.state;
            const local=app.filterModel() && (op==='input' || op==='scroll');
            const before=calls;
            const actual=app.prepare({width,height},op,id,value);
            if (local) {
                assert.equal(calls,before,'Retained '+op+' reentered Wisp');
                retained++;
            }
            const pane=result.scene.items.find(n=>n.retainedFilter);
            if (pane) delete pane.retainedFilter;
            assert.deepEqual(actual,result.scene,JSON.stringify({op,id,value,width,height}));
            cases++;
            return actual;
        }
        compare('open-catalog');
        for (const family of ['all','Base','Styled','Text','Examples']) {
            compare('activate','catalog/family/'+family);
            for (const q of ['a','no such result','COMPONENT/','text view','a','☀','']) compare('input','catalog/search',q);
            compare('input','catalog/search','a');
            compare('key','catalog/search','Return');
            compare('activate','catalog/back');
        }
        compare('activate','catalog/family/all');
        compare('input','catalog/search','e');
        // Partial trailing rows, a page boundary, last-page clamp, and
        // ordered pending search + scroll before an activation and Back.
        let visible;
        for(const y of [1,55,56,112,305,560,925,99999,113]) {
            visible=compare('scroll','catalog/index-scroll',String(y));
        }
        compare('activate',visible.items.find(n=>n.action && n.id.startsWith('catalog/go/')).id);
        compare('activate','catalog/back');
        assert.ok(app.filterModel(),'Expected retained filter after scrolling');
        compare('input','catalog/search','Button');
        compare('activate','catalog/go/base/button');
        compare('activate','catalog/back');
        assert.ok(app.filterModel(),'Expected retained filter on Back');
        compare('input','catalog/search','layer');
        compare('input','catalog/search','');
        compare('activate','catalog/list/1');
        compare('input','catalog/search','component/avatar');
        compare('key','catalog/search','Escape');
    }
    assert.ok(retained>0);
    console.log(cases+' projections matched full Foil, '+retained+' queries and scrolls stayed out of Wisp');
} finally {program.close();}

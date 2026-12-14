// Compare the compiled, navigable catalog with the checked-in reference inventory.
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {resolve,join} from 'node:path';
import {openGalleryRuntime} from './enki.mjs';
import {createPreparedScene} from './prepared-scene.mjs';

const base='accordion alert-dialog avatar button calendar checkbox collapsible color-picker combobox date-picker dialog dock editor getting-started grid-layout history hover-card input link motion nav-stack number-input otp-input pagination plot popover popup progress radio radio-group resizable scrollbar select sheet slider switch table tabs text-selection text-view textarea time-field toast toggle toggle-group toolbar tooltip tree virtual-list'.split(' ');
const {components}=JSON.parse(await readFile(new URL('../gallery/component-catalog.json',import.meta.url)));
const dir=join(resolve(process.argv[2]),'wasm');
const [wasm,pin]=await Promise.all(['wisp.wasm','checkbox.pin.json'].map(file=>readFile(join(dir,file))));
const runtime=await openGalleryRuntime({wasm,pin,story:'catalog'});
try {
    const adapter=createPreparedScene(runtime);
    const viewport={type:'viewport',width:1024,height:768};
    let index=adapter.dispatch(viewport);
    let page=0;
    const slugs=[],withoutPicker=[];
    for (;;) {
        for (const pane of index.scrollPanes) assert.ok(pane.offset<=pane.maxOffset,'Index scroll offset exceeds its range on page '+page);
        for (const hit of index.items.filter(item=>item.action && item.id.startsWith('catalog/go/'))) {
            const slug=hit.id.slice(11);
            assert.ok(!slugs.includes(slug),'Duplicate '+slug);
            slugs.push(slug);
            const body=adapter.dispatch({type:'activate',id:hit.id});
            assert.equal(body.page,'catalog/'+slug);
            assert.ok(body.items.some(n=>!n.id.startsWith('catalog/')),'Empty story '+slug);
            const panes=new Set(body.scrollPanes.map(pane=>pane.id));
            for (const item of body.items) {
                const owner=slug+' / '+item.id;
                assert.ok(!item.pane || panes.has(item.pane),'Missing scroll pane for '+owner);
                assert.notEqual(item.stroke,'','Empty stroke on '+owner);
                const folds=item.codeEditor?.folds || [];
                for (let i=1;i<folds.length;i++) assert.ok(folds[i-1].first<folds[i].first,'Unordered fold in '+owner);
            }
            const dismiss=body.items.findLast(item=>item.interaction==='dismiss');
            if (body.items.some(item=>item.modal) && dismiss) adapter.dispatch({type:'dismiss',id:dismiss.id});
            if (process.argv.includes('--inspect')) {
                const open=adapter.dispatch({type:'activate',id:'catalog/inspect'});
                assert.equal(open.page,'inspect/'+slug);
                assert.ok(open.items.some(n=>n.id.startsWith('source/')),'No original for '+slug);
                assert.ok(open.items.some(n=>n.id.startsWith('variant/')),'No preview for '+slug);
                assert.ok(open.items.every(n=>!n.action || /^(pick|catalog\/paint)\//.test(n.id)),'Leaked binding for '+slug);
                if (!open.items.some(n=>n.action && n.id.startsWith('pick/source/'))) withoutPicker.push(slug);
                const back=adapter.dispatch({type:'activate',id:'catalog/paint/cancel'});
                assert.equal(back.page,body.page);
            }
            index=adapter.dispatch({type:'activate',id:'catalog/back'});
            assert.ok(index.items.some(item=>item.id===hit.id),'Back lost the list position for '+slug);
        }
        const next='catalog/list/'+(++page);
        if (!index.items.some(item=>item.id===next && item.action)) break;
        index=adapter.dispatch({type:'activate',id:next});
    }
    const report={stories:slugs.length,examples:slugs.filter(s=>!s.includes('/'))};
    if(process.argv.includes('--inspect')) {
        report.inspector={opened:slugs.length,withoutPicker};
        if(withoutPicker.length) process.exitCode=1;
    }
    for (const [family,targets] of [['base',base],['component',Object.keys(components)]]) {
        const mounted=slugs.filter(s=>s.startsWith(family+'/')).map(s=>s.slice(family.length+1)).sort();
        assert.ok(mounted.every(s=>targets.includes(s)),'Unrecognized '+family+' route');
        report[family]={mounted:mounted.length,total:targets.length,missing:targets.filter(s=>!mounted.includes(s)).sort()};
    }
    console.log(JSON.stringify(report,null,2));
    if (process.argv.includes('--require-complete') && (report.base.missing.length || report.component.missing.length)) process.exitCode=1;
} finally {runtime.close();}

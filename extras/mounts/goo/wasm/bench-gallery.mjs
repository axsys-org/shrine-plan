// Replay the Foil resize plan on both public drivers. Only the request is timed.
import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {readFileSync} from 'node:fs';
import {join,resolve} from 'node:path';
import {galleryFixture,galleryRoutes} from './gallery-fixture.mjs';
import {openPlanProgram,createGalleryInstance} from './enki.mjs';

const [plan,site,driver,build,mode]=process.argv.slice(2);
if(!build || (mode && mode!=='--charts')) throw Error('Usage: bench-gallery.mjs PLAN.json SITE test-retained NATIVE_PACKAGE [--charts]');
const workload=JSON.parse(readFileSync(plan));
const {warmup}=workload;
const {cases,pages,pane}=mode ? workload.charts : workload;
const events=Object.values(cases).flat();
const input=JSON.stringify({events,pane});
const assets=await galleryFixture(site,null);
assert.ok(assets.pin.equals(readFileSync(join(build,'gallery.p6'))),'Native and WASM gallery pins differ');
const program=await openPlanProgram({...assets,display:true});
const samples=[];
try {
    const routes=pages??await galleryRoutes(createGalleryInstance(program,'catalog'),{width:1024,height:768});
    assert.ok(routes.length && events.length && Number.isInteger(warmup) && warmup>=0);
    for(const page of routes){
        const native=JSON.parse(execFileSync(driver,[resolve(build),'--sweep',page],{input,stdio:['pipe','pipe','pipe']}));
        const app=createGalleryInstance(program,'catalog',undefined,page);
        const wasm=events.map(event=>{
            const start=performance.now();
            const scene=app.prepare(event);
            const ms=performance.now()-start;
            assert.equal(scene.page,'catalog/'+page);
            return ms;
        });
        for(const [target,times] of Object.entries({native,wasm})){
            assert.equal(times.length,events.length);
            let start=0;
            for(const [name,sizes] of Object.entries(cases)){
                const measured=times.slice(start+warmup,start+sizes.length);
                start+=sizes.length;
                assert.ok(measured.length && measured.every(t=>t>0 && Number.isFinite(t)));
                const sorted=measured.toSorted((a,b)=>a-b);
                samples.push({target,page,name,p95:sorted[Math.ceil(sorted.length*.95)-1],
                              max:sorted.at(-1),late:measured.filter(t=>t>1000/240).length,ms:measured});
            }
        }
    }
} finally { program.close(); }
for(const target of ['native','wasm']){
    const rows=samples.filter(r=>r.target===target).sort((a,b)=>b.p95-a.p95);
    const late=rows.filter(r=>r.p95>1000/240);
    console.error(target,JSON.stringify({pages:new Set(rows.map(r=>r.page)).size,
        failures:[...new Set(late.map(r=>r.page))],cases:rows.length,failedCases:late.length,
        events:rows.reduce((n,r)=>n+r.ms.length,0),late:rows.reduce((n,r)=>n+r.late,0),
        worst:rows[0].p95,page:rows[0].page,sequence:rows[0].name}));
}
console.log(JSON.stringify(samples));

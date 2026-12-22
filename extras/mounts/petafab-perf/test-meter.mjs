import assert from 'node:assert/strict';
import {createMeter} from './meter.mjs';
import {createStage} from '../petafab-engine/core.mjs';

let now=0;
const meter=createMeter(()=>now);
const stage=createStage({
    call(token,op) {
        if(op==='manifest') return '{"engine":1}';
        if(op==='layout') {now+=1;return '[]';}
        now+=0.25;
        return '{"token":"ok"}';
    },close(){}
},meter.observer);
const renderer={submit(){now+=0.5;}};
stage.resize(200,300,1);
stage.dispatch({op:'key'},2);
now+=3;
stage.present(renderer,5);
now=500;
assert.deepEqual(meter.sample(),{rate:2,size:1,stage:1500,render:500,work:2000,
    wait:3000,reused:0,history:[2000]});
meter.pause(true);
stage.present(renderer,6);
assert.equal(meter.total,1);
meter.pause(false);
stage.dispatch({op:'move'},7);
meter.observer.idle();
now+=60000;
stage.present(renderer,now);
assert.deepEqual(meter.sample().history,[2000,500]);
assert.equal(meter.sample().reused,1);
meter.reset();
assert.equal(meter.sample().size,0);
// Fill past capacity. p95 uses nearest rank, and the chart is chronological.
for(let i=1;i<=300;i++) stage.present({submit(){now+=i;}},now);
const sample=meter.sample();
assert.equal(sample.size,240);
assert.equal(sample.work,288000);
assert.equal(sample.reused,240);
assert.deepEqual(sample.history,Array.from({length:48},(_,i)=>(i+253)*1000));
assert.equal(meter.sample().rate,0);
stage.close();
console.log('Stage sampling, coalescing, idle time, pause, reset and bounded p95 passed');

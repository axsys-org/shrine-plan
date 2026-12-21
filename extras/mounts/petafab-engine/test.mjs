import assert from 'node:assert/strict';
import {createStage,submission} from './core.mjs';
import {firstDifference} from './inspect.mjs';
const calls=[];
let closed=0;
function mock() {
    return createStage({
        call(...args) {
            calls.push(args);
            const [token,op]=args;
            if(op==='manifest') return '{"engine":1}';
            if(op==='layout') return '[[1]]';
            return JSON.stringify({token:token+'x',...(op==='init'?{items:[2],controls:[3],capture:true}:{})});
        },
        close(){closed++;}
    });
}
// A change past one page must identify the child instead of blaming the parent.
function graph(pin) {
    return {pin,inspectPin(path,start=0) {
        const parts=path.length?[]:Array.from({length:33},(_,i)=>i===32?pin+'child':String(i));
        return {hash:path.length?pin+'child':pin,parts:parts.slice(start,start+32),count:parts.length};
    }};
}
assert.equal(firstDifference(graph('a'),graph('a')),null);
assert.deepEqual(firstDifference(graph('a'),graph('b')).path,[32]);
const a=mock(),b=mock();
a.resize(500,600,1);b.resize(200,300,1);
const frames=[];
const renderer={submit:(...a)=>frames.push(a)};
a.dispatch({op:'move',device:'pen',pointer:12,pressure:.25,buttons:1,shift:true,ctrl:true,x:123.2,y:455},2);
assert.deepEqual(calls.at(-1),['x','move','123','455','','2','500','600','00110000|pen|12|250|1']);
a.present(renderer,2);
a.present(renderer,3);
assert.deepEqual(frames.map(f=>f[2]),[true,false]);
assert.deepEqual(frames[0][0].items,[2]);
assert.deepEqual(frames[0][1],[[1]]);
assert.equal(a.state.capture,undefined);
assert.equal(b.state.token,'x');
a.invalidate();a.present(renderer,4);assert.ok(frames.at(-1)[2]);
a.resize(200,300,5);a.present(renderer,5);assert.ok(frames.at(-1)[2]);
const state={animate:true,samplers:[{texture:0,uniform:'tile',focus:'origin'}],uniforms:{gain:50,offset:[100,200]}};
assert.deepEqual(submission(state,[{x:10,y:70}],800,900,750).uniforms,
    {time:[.75],size:[800,900],gain:[.05],offset:[.1,.2],origin:[.1,.7]});
assert.throws(()=>submission(state,[],1,1,0),/Unknown texture/);
a.close();a.close();b.close();assert.equal(closed,2);
assert.throws(()=>a.dispatch({op:'key'},8),/closed/);
// Resolve before init, retry a missing service, and keep inventory out of each frame.
const ops=[];
const portable=createStage({
    entry:'test/program',
    query(token,op,x,y,key) {
        if(op==='@surface') return [];
        ops.push(op);
        if(op==='manifest') return {engine:1,inlinePlates:true,provision:true};
        if(op==='providers') {
            const ready=key==='/io/render/canvas|/io/text/shape/hb';
            return {ready,missing:ready?[]:['/io/text/shape'],bindings:[]};
        }
        return {token:'ok'};
    },
    close(){}
});
assert.throws(()=>portable.resize(10,10,1),/\/io\/text\/shape/);
assert.equal(portable.state,undefined);
assert.throws(()=>portable.provision(['/a|/b']),/address/);
portable.setTypography({address:'/io/text/shape/hb'});
portable.provision(['/io/render/canvas']).bindings.push('outside');
portable.resize(10,10,2);
portable.dispatch({op:'move'},3);
portable.resize(20,10,4);
assert.deepEqual(ops,['manifest','providers','providers','init','move','resize']);
assert.deepEqual(portable.describe().providers,['/io/render/canvas','/io/text/shape/hb']);
assert.deepEqual(portable.describe().capabilities,[{binding:'test/program',contract:'mount',status:'active',
    ready:true,missing:[],bindings:[]}]);
assert.throws(()=>portable.setTypography({}),/mounted/);
assert.throws(()=>portable.provision([]),/mounted/);
portable.close();
// A resize can update just one plate. The second slot and display list survive.
const inline=createStage({
    call(token,op) {
        if(op==='manifest') return '{"engine":1,"inlinePlates":true}';
        assert.notEqual(op,'layout');
        if(op==='init') return '{"token":"1","items":[1],"runs":{"body":{"indices":[4],"offsets":[0,600]}},"plates":{"0":[2],"1":[3]}}';
        if(op==='bad') return '{"token":"bad","plates":{"0":[99],"invalid":[]}}';
        if(op==='resize') return '{"token":"2","plates":{"0":[4]}}';
        return '{"token":"3","plates":{"1":[]}}';
    },
    close(){}
});
inline.resize(500,600,1);
inline.present(renderer,1);
inline.resize(502,600,2);
inline.present(renderer,2);
assert.deepEqual(frames.at(-1)[1],[[4],[3]]);
assert.deepEqual(inline.state.items,[1]);
assert.deepEqual(inline.state.runs.body,{indices:[4],offsets:[0,600]});
assert.throws(()=>inline.dispatch({op:'bad'},3),/Invalid plate/);
assert.equal(inline.state.token,'2');
assert.equal(inline.dirty,false);
inline.dispatch({op:'key'},3);
inline.present(renderer,3);
assert.deepEqual(frames.at(-1)[1],[[4],[]]);
assert.ok(frames.at(-1)[2]);
inline.close();
const invalid={call:()=>'{"engine":2}',close(){this.closed=true;}};
assert.throws(()=>createStage(invalid),/Unsupported/);
assert.ok(invalid.closed);
const fallback=createStage({
    call(token,op) {
        if(op==='manifest') return '{"engine":1,"inlinePlates":true}';
        return JSON.stringify({token:'s',still:op==='init'?0:1});
    },close(){}
});
fallback.resize(1,1,1);
fallback.present(renderer,1);
fallback.dispatch({op:'move'},2);
assert.equal(fallback.dirty,true);
fallback.present(renderer,2);
fallback.dispatch({op:'move'},3);
assert.equal(fallback.dirty,false);
fallback.close();
// The old token, geometry and tickets survive an interrupted shape exchange.
let measures=0,broken=true;
const shaping=createStage({
    call(token,op,x,y,key,time,w,h,flags) {
        if(op==='manifest') return '{"engine":1,"inlinePlates":true}';
        if(op==='init') return '{"token":"1","items":[1],"controls":[{"id":"field","actions":["replace"]}]}';
        if(op==='resize') return '{"token":"partial","shape":"probe","items":[2]}';
        if(op==='shaped'){
            assert.equal(token,'partial');
            assert.equal(key,'gaps');
            return broken?'{"token":"partial","shape":"probe"}':'{"token":"2"}';
        }
        assert.equal(token,'2');
        assert.equal(op,'replace');
        assert.equal(flags,'00000000|action||0|0|3|0|0|0|1250|100|field');
        return '{"token":"3"}';
    },close(){}
});
shaping.resize(10,20,1);
shaping.present(renderer,1);
const first=shaping.revision;
assert.throws(()=>shaping.resize(11,21,2),/Missing typography/);
shaping.setTypography({measure(request){assert.equal(request,'probe');measures++;return 'gaps';}});
assert.throws(()=>shaping.resize(11,21,3),/Too many shape/);
assert.equal(measures,8);
assert.equal(shaping.revision,first);
assert.equal(shaping.dirty,false);
assert.equal(shaping.state.token,'1');
assert.deepEqual(shaping.state.items,[1]);
broken=false;
shaping.resize(11,21,4,{scale:1.25,safeTop:3,keyboardHeight:100});
assert.equal(shaping.revision,first+1);
assert.deepEqual(shaping.state.items,[2]);
shaping.dispatch({op:'replace',target:'field',device:'action',key:'ok'},5);
shaping.close();
assert.throws(()=>shaping.describe(),/inactive/);
console.log('Session isolation, input encoding and atomic shape continuations passed');

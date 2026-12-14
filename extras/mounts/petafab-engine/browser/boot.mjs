import {openPlanProgram} from '../../enki.mjs';
import {mount} from './host.mjs';
async function bytes(path) {
    const response=await fetch(path);
    if(!response.ok) throw Error(path+' '+response.status);
    return response.arrayBuffer();
}
const [wasm,pin]=await Promise.all(['wisp.wasm','site.pin.json'].map(bytes));
// Synchronous, page-local opt-in. A normal boot installs no observers.
const options={};
window.dispatchEvent(new CustomEvent('petafab:boot',{detail:options}));
const {observer}=options;
const program=await openPlanProgram({wasm,pin,observer});
const [back,canvas]=document.querySelectorAll('canvas');
const host=await mount({program,observer,back,canvas,mirror:document.querySelector('aside'),assets:new URL('assets/',document.baseURI)});
observer?.ready?.(host);
if(new URL(location.href).searchParams.get('inspect')==='1'){
    window.petafab=Object.freeze({describe:host.describe,inspectPin:host.inspectPin,
        get backend(){return host.backend;},get fallback(){return host.fallback;},
        invoke(ticket,value){
            const result=host.invoke(ticket,value);
            return result.ok?{ok:true}:result;
        }});
}

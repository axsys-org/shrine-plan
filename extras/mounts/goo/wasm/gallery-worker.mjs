// Run the Foil reducer serially while the browser thread paints input and selection.
import {openWebScene} from './prepared-scene.mjs';

let app,start,work,published;
const observer={
    begin(){start=performance.now();},
    reply(){work+=performance.now()-start;}
};
let nextExport=0;
const exportsById=new Map();
self.onmessage=async ({data:{seq,op,arg,scroll}})=>{
    try {
        let value,source,transfer;
        if (scroll) app.dispatch(scroll);
        work=0;
        if (op==='open') {
            app=await openWebScene(arg,arg.profile?observer:undefined);
            // Share the already compiled, stateless Foil kernels with the input thread.
            value=Object.fromEntries(Object.entries(app.geometry).filter(([,v])=>typeof v!=='function'));
        } else if (op==='describe') {
            value=app.describe();
        } else if (op==='pin') {
            value=app.inspectPin(arg.path,arg.start);
        } else if (op==='event' || op==='invoke') {
            const outcome=op==='invoke'?app.invoke(arg.ticket,arg.value):null;
            if(outcome && !outcome.ok) {self.postMessage({seq,value:outcome});return;}
            if (!outcome) app.dispatch(arg);
            // plan.mjs slices display out of evaluator memory. Give the window
            // sole ownership. The worker needs only the detached view's identity.
            const snapshot=app.snapshot();
            source=snapshot.source;
            value={offset:snapshot.offset};
            if (source!==published || source.saveFile) {
                if (published && source.display===published.display) value.source={...source,display:null};
                else {
                    value.source=source;
                    transfer=[source.display.buffer];
                }
            }
            if (source.saveFile) {
                const exportId=++nextExport;
                exportsById.set(exportId,app.fileChunks(source.saveFile));
                value.source={...value.source,saveFile:{...source.saveFile,exportId}};
            }
            if(outcome) value={ok:true,reply:value};
        } else if (op==='read') {
            const chunks=exportsById.get(arg);
            if (!chunks) throw Error('Unknown gallery export');
            value=[];
            for (let i=0;i<16;i++) {
                const step=chunks.next();
                if (step.done) break;
                value.push(step.value);
            }
        } else if (op==='close-export') {
            exportsById.delete(arg);
        } else throw Error('Unknown gallery worker request');
        self.postMessage({seq,value,work},transfer);
        if (source) published=source;
    } catch (error) {self.postMessage({seq,error:error.stack || String(error)});}
};

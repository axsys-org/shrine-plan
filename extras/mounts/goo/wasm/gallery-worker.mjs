// Run the Foil reducer serially while the browser thread paints input and selection.
import {openWebScene} from './prepared-scene.mjs';

let app,start,work,sentBank;
const observer={
    begin(){start=performance.now();},
    reply(){work+=performance.now()-start;}
};
let nextExport=0;
const exportsById=new Map();
self.onmessage=async ({data:{seq,op,arg,prior}})=>{
    try {
        let value;
        work=0;
        if (prior) for (const event of prior) app.dispatch(event);
        if (op==='open') {
            app=await openWebScene(arg,arg.profile?observer:undefined);
            // Share the already compiled, stateless Foil kernels with the input thread.
            value={module:app.geometry.module,bindings:app.geometry.bindings};
        } else if (op==='describe') {
            value=app.describe();
        } else if (op==='pin') {
            value=app.inspectPin(arg.path,arg.start);
        } else if (op==='event' || op==='invoke') {
            const outcome=op==='invoke'?app.invoke(arg.ticket,arg.value):null;
            if(outcome && !outcome.ok) {self.postMessage({seq,value:outcome});return;}
            value=outcome?outcome.reply:app.dispatch(arg);
            if (value.saveFile) {
                const exportId=++nextExport;
                exportsById.set(exportId,app.fileChunks(value.saveFile));
                value={...value,saveFile:{...value.saveFile,exportId}};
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
        const model=op==='event'||op==='invoke' ? app.filterModel() : undefined;
        const bank=model && !sentBank ? app.filterBank() : undefined;
        self.postMessage({seq,value,model,bank,work});
        if (bank) sentBank=true;
    } catch (error) {self.postMessage({seq,error:error.stack || String(error)});}
};

// SDL waits in the main thread. Queue a request before waking that wait.
// No background timer, polling or second copy of the stage.
import {createRequire} from 'node:module';
import {resolve} from 'node:path';
import {once} from 'node:events';
import {Worker,MessageChannel,receiveMessageOnPort,parentPort,workerData,isMainThread} from 'node:worker_threads';
import {attach,answer} from './window.mjs';
const require=createRequire(import.meta.url);

if(!isMainThread) {
    const {driver,id,identity,port}=workerData;
    const native=require(driver);
    const send=packet=>{
        port.postMessage(packet);
        native(JSON.stringify({op:'wake',id}));
    };
    await attach(process.env.PETAFAB_LIVE,identity,async packet=>{
        send(packet);
        return (await once(port,'message'))[0];
    },()=>parentPort.postMessage('ready'));
    send(null);
}

export async function pair(win,file) {
    const driver=resolve(file);
    const id=JSON.parse(require(driver)('{"op":"wakeId"}'));
    const {session,pin,entry}=win.describe();
    const {port1,port2}=new MessageChannel();
    const worker=new Worker(new URL(import.meta.url),{
        workerData:{driver,id,identity:{session,pin,entry},port:port2},transferList:[port2]
    });
    await once(worker,'message');
    console.log('Paired SDL window',entry);
    const app={describe:win.describe,inspectPin:win.inspectPin,invoke(ticket,value){
        const reply=win.invoke(ticket,value);
        if(!reply.ok) return reply;
        win.frame();
        return {ok:true};
    }};
    return {
        drain(){
            const next=receiveMessageOnPort(port1);
            if(!next) return;
            if(next.message===null) {
                console.log('Detached SDL window',entry);
                port1.close();
                return;
            }
            try {port1.postMessage(answer(app,next.message));}
            catch {port1.postMessage({status:500});}
        },
        close(){port1.close();return worker.terminate();}
    };
}

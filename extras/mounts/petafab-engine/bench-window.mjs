// Drive native Wayland configure requests separately from the iframe workload.
// Only the isolated Sway created by bench-wayland may receive IPC commands.
import {execFileSync} from 'node:child_process';
import {createConnection} from 'node:net';
import {once} from 'node:events';
import {setTimeout as sleep} from 'node:timers/promises';

export async function resizeWindow(page,count,hz) {
    if(count>210*180) throw Error('Too many window sizes');
    if(!process.env.SWAYSOCK?.startsWith('/dev/shm/peta-wl.') || !process.env.WAYLAND_TRACE_DIR)
        throw Error('Requires the private bench-wayland socket');
    const sway=(...args)=>JSON.parse(execFileSync('swaymsg',['-r',...args]));
    const outputs=sway('-t','get_outputs');
    if(outputs.length!==1 || outputs[0].name!=='HEADLESS-1') throw Error('Wrong test output');
    await sleep(700);
    sway('fullscreen disable, border none, gaps right current set 302, gaps bottom current set 180');
    await page.waitForFunction(()=>innerWidth===1064 && innerHeight<=740);
    await sleep(300);
    const bar=await page.evaluate(()=>740-innerHeight);
    if(bar<0 || bar>=120) throw Error('Unexpected browser decorations');
    // Each sweep uses one extra pixel of height to give each size a unique
    // ID, even if Sway or Chromium coalesces several requests.
    const sizes=Array.from({length:count},(_,i)=>({id:i+1,
        width:1063-(i+1)*17%210,height:740-bar+Math.floor(i/210)}));
    await page.evaluate(({bar,sizes})=>{
        window.tagTop=120-bar;
        window.ids=new Map(sizes.map(s=>[s.width*10000+s.height,s.id]));
        window.log.length=0;
    },{bar,sizes});
    const socket=createConnection(process.env.SWAYSOCK);
    const replies=[];
    socket.on('data',buf=>replies.push(buf));
    await once(socket,'connect');
    const ms=()=>Number(process.hrtime.bigint())/1e6;
    const start=ms();
    try {
        for(const size of sizes) {
            const command='gaps right current set '+(1366-size.width)+', gaps bottom current set '+(920-size.height-bar);
            const packet=Buffer.alloc(14+command.length);
            packet.write('i3-ipc');
            packet.writeUInt32LE(command.length,6);
            packet.write(command,14);
            const target=start+size.id*1000/hz;
            while(ms()<target) await sleep(Math.max(0,target-ms()-0.3));
            size.requested=ms();
            if(!socket.write(packet)) await once(socket,'drain');
        }
        await sleep(750);
    } finally {socket.destroy()}
    const response=Buffer.concat(replies);
    let ack=0;
    for(let i=0;i<response.length;){
        const end=i+14+response.readUInt32LE(i+6);
        if(!JSON.parse(response.toString('utf8',i+14,end)).every(r=>r.success)) throw Error('Resize rejected');
        ++ack;
        i=end;
    }
    if(ack!==count) throw Error('Missing Sway IPC acknowledgements');
    const frames=await page.evaluate(()=>window.log);
    if(frames.some(f=>!f.id))throw Error('Unrecognized window dimensions');
    console.log('Sway requests',count,'resize submissions',frames.length,'chrome height',bar);
    return {writes:sizes,frames};
}

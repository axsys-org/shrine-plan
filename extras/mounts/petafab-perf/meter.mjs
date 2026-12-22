// One record per successful submission. Do not retain events, replies or tokens.
const capacity=240;
const micros=ms=>Math.max(0,Math.round(ms*1000));
export function createMeter(clock=()=>performance.now()) {
    const ring=new Array(capacity);
    let start,stage,first,submit,clean,total,count,since,paused=false;
    function interval() {
        start=undefined;
        stage=0;
        first=undefined;
        submit=undefined;
    }
    function reset() {
        interval();
        count=total=0;
        since=clock();
        ring.fill(undefined);
    }
    reset();
    const observer={
        idle:interval,
        worker(duration,requested) {
            if(paused) return;
            first??=requested;
            stage+=duration;
        },
        begin() {
            if(paused) return;
            start=clock();
            first??=start;
        },
        reply() {
            if(!paused) stage+=clock()-start;
        },
        submit(dirty) {
            if(paused) return;
            clean=!dirty;
            submit=clock();
        },
        submitted() {
            if(paused) return;
            const render=clock()-submit;
            ring[total++%capacity]={stage:micros(stage),render:micros(render),work:micros(stage+render),
                wait:micros(first===undefined?0:submit-first-stage),clean};
            count++;
            interval();
        }
    };
    function sample() {
        const now=clock();
        const rate=now>since?Math.round(1000*count/(now-since)):0;
        since=now;
        count=0;
        const size=Math.min(total,capacity);
        const frames=Array.from({length:size},(_,i)=>ring[(total-size+i)%capacity]);
        const p95=field=>frames.map(f=>f[field]).sort((a,b)=>a-b)[Math.ceil(.95*size)-1]??0;
        return {rate,size,work:p95('work'),stage:p95('stage'),render:p95('render'),
            reused:frames.filter(f=>f.clean).length,wait:p95('wait'),history:frames.slice(-48).map(f=>f.work)};
    }
    function pause(value) {
        if(paused===value) return;
        paused=value;
        count=0;
        since=clock();
        interval();
    }
    return {observer,sample,pause,reset,get total(){return total;}};
}

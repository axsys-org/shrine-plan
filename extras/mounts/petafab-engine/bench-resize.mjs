// Run against a served engine site. Attach timing observers only in the benchmark.
// A same-origin frame changes the actual viewport at browser speed without
// a DevTools round trip per sample. Submission ends at the last canvas call.
import {createRequire} from 'node:module';
import {writeFileSync} from 'node:fs';
const {chromium}=createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE||'playwright');
const url=new URL(process.env.DOCS_URL||'http://127.0.0.1:8772/petafab-engine/');
const hz=Number(process.env.HZ||240),count=Number(process.env.COUNT||1200);
if(!Number.isFinite(hz)||hz<=0||!Number.isSafeInteger(count)||count<2) throw Error('Invalid HZ or COUNT');
const output=process.env.WAYLAND_TRACE_DIR;
const detail=process.env.DETAIL==='1';
const nativeWindow=!!output&&process.env.WINDOW_RESIZE==='1';
const args=process.env.PACED==='1'?[]:['--disable-frame-rate-limit','--disable-gpu-vsync'];
if(output){
    if(!process.env.WAYLAND_DISPLAY || count*3>65535) throw Error('Invalid Wayland bench setup');
    args.push('--ozone-platform=wayland','--force-device-scale-factor=1','--kiosk');
}
if(process.env.GPU==='1') args.push('--enable-gpu');
if(process.env.GPU==='vulkan') args.push('--enable-gpu','--use-gl=angle','--use-angle=vulkan',
    '--enable-features=Vulkan','--disable-vulkan-surface');
const browser=await chromium.launch({headless:!output,executablePath:process.env.CHROMIUM,args});
try {
    const page=await browser.newPage({viewport:output?null:{width:1366,height:920}});
    const session=await browser.newBrowserCDPSession();
    const {gpu}=await session.send('SystemInfo.getInfo');
    console.log(JSON.stringify({renderer:gpu.auxAttributes.glRenderer,canvas:gpu.featureStatus['2d_canvas'],
        compositing:gpu.featureStatus.gpu_compositing,raster:gpu.featureStatus.rasterization}));
    const events=[];
    if(output||detail){
        session.on('Tracing.dataCollected',({value})=>events.push(...value));
        await session.send('Tracing.start',{categories:detail?'blink.user_timing,devtools.timeline,v8,disabled-by-default-v8.gc':'blink.user_timing',transferMode:'ReportEvents'});
    }
    const errors=[];
    page.on('pageerror',e=>{errors.push(e);console.error(e.message)});
    const test=new URL('bench-frame.html',url);
    await page.route(test.href,route=>route.fulfill({contentType:'text/html',body:
        '<style>body{margin:0}iframe{border:0}</style><iframe width="1064" height="740" src="./"></iframe>'}));
    await page.addInitScript(({output,detail,nativeWindow})=>{
        if(!nativeWindow && window===parent) return;
        const now=()=>parent.performance.now();
        window.log=[];
        let sample;
        window.resizing=()=>{
            const id=nativeWindow?window.ids?.get(innerWidth*10000+innerHeight):parent.requestId;
            sample={id,event:now(),width:innerWidth,height:innerHeight};
            if(detail) performance.mark('prepare-'+sample.id);
        };
        window.prepared=()=>{if(sample) {
            sample.prepared=now();
            if(detail) performance.mark('ready-'+sample.id);
        }};
        window.submitted=()=>{
            if(sample) window.lastPaintId=sample.id;
            if(output && window.lastPaintId){
                const ctx=document.querySelectorAll('canvas')[1].getContext('2d');
                const a=window.lastPaintId>>8,b=window.lastPaintId&255;
                ctx.save();
                ctx.fillStyle='rgb('+a+','+b+','+(a^b^165)+')';
                ctx.fillRect(120,window.tagTop??120,20,20);
                ctx.restore();
            }
            if(sample) {
                sample.submitted=now();
                window.log.push(sample);
                sample=null;
            }
            window.ready=true;
        };
        addEventListener('petafab:boot',e=>{
            e.detail.observer={
                begin(op){if(op==='resize'||op==='init') window.resizing();},
                reply(op){if(op==='resize'||op==='init') window.prepared();},
                submitted:window.submitted,
                pinStart:detail?()=>performance.mark('wasm-'+parent.requestId):undefined,
                pinEnd:detail?()=>performance.mark('reply-'+parent.requestId):undefined
            };
        });
    },{output:!!output,detail,nativeWindow});
    if(process.env.CONTROL==='1'){
        if(!nativeWindow) throw Error('Plain canvas control requires WINDOW_RESIZE=1');
        // No pin, fonts, engine or application code in this diagnostic page.
        await page.route(url.href,route=>route.fulfill({contentType:'text/html',body:
            `<style>body{margin:0;overflow:hidden}canvas{position:fixed;inset:0}</style><canvas></canvas><canvas></canvas>
            <script>
              const c=document.querySelectorAll('canvas')[1],g=c.getContext('2d');
              function draw(){
                window.resizing();
                c.width=innerWidth;c.height=innerHeight;
                window.prepared();
                g.fillStyle='#fff';g.fillRect(0,0,c.width,c.height);
                window.submitted();
              }
              addEventListener('resize',draw);draw();
            </script>`}));
    }
    await page.goto(nativeWindow?url.href:test.href);
    await page.waitForFunction(()=>window.ready||frames[0]?.ready);
    if(output) {
        console.log('Wayland viewport',await page.evaluate(()=>[innerWidth,innerHeight,devicePixelRatio]));
        if(!await page.evaluate(()=>innerHeight===920 && innerWidth===1366)){
            await page.mouse.click(1100,200);
            await page.evaluate(()=>document.documentElement.requestFullscreen());
        }
        await page.waitForFunction(()=>innerWidth===1366 && innerHeight===920 && devicePixelRatio===1,null,{timeout:5000});
    }
    const sync=name=>page.evaluate(n=>performance.mark(n).startTime,name);
    const first=await sync('resize-start');
    const pct=(values,p)=>{
        const ordered=values.slice().sort((a,b)=>a-b);
        return +ordered[Math.ceil(ordered.length*p/100)-1].toFixed(3);
    };
    const traces={};
    if(nativeWindow){
        const {resizeWindow}=await import('./bench-window.mjs');
        traces.window=await resizeWindow(page,count,hz);
    }
    for(const profile of nativeWindow?[]:['desktop','phone','breakpoint']){
        const result=await page.evaluate(async({count,hz,profile,offset})=>{
            const viewport=document.querySelector('iframe'),app=frames[0];
            const writes=[];
            // Step through wrap widths, then force a sidebar transition each time.
            const size=i=>profile==='desktop'?[1063-i*17%210,740]:
                profile==='phone'?[310+i*19%390,800]:[i%2?849:850,740];
            const raf=()=>new Promise(resolve=>requestAnimationFrame(resolve));
            const set=([w,h])=>{
                if(viewport.width!==String(w)) viewport.width=w;
                if(viewport.height!==String(h)) viewport.height=h;
            };
            window.requestId=0;
            set(size(0));
            await new Promise(r=>setTimeout(r,100));
            app.log.length=0;
            const start=performance.now();
            for(let i=1;i<=count;i++){
                const target=start+i*1000/hz;
                do {await raf()} while(performance.now()<target);
                const [width,height]=size(i);
                window.requestId=offset+i;
                writes.push({id:requestId,width,height,requested:performance.now()});
                set([width,height]);
            }
            await new Promise(r=>setTimeout(r,100));
            return {writes,frames:app.log.slice()};
        },{count,hz,profile,offset:count*Object.keys(traces).length});
        const {writes,frames}=result;
        traces[profile]=result;
        const matched=frames.length===count && frames.every(({width,height,prepared},i)=>
            frames[i].id===writes[i].id && prepared!==undefined && width===writes[i].width && height===writes[i].height);
        if(!matched) {
            console.error(profile,'unmatched viewport updates',frames.length,'submissions for',count,'requests');
            process.exitCode=1;
            continue;
        }
        const report={profile,count,hz,observedHz:+((count-1)*1000/(frames.at(-1).event-frames[0].event)).toFixed(1)};
        for(const [label,from,to] of [['dispatch','requested','event'],['prep','event','prepared'],
            ['draw','prepared','submitted'],['eventToSubmit','event','submitted'],['requestToSubmit','requested','submitted']]){
            const times=frames.map((r,i)=>r[to]-(from==='requested'?writes[i][from]:r[from]));
            report[label]={p50:pct(times,50),p95:pct(times,95),p99:pct(times,99),overBudget:times.filter(n=>n>1000/hz).length};
        }
        console.log(JSON.stringify(report));
    }
    const last=await sync('resize-end');
    if(output||detail){
        const done=new Promise(resolve=>session.once('Tracing.tracingComplete',resolve));
        await session.send('Tracing.end');
        await done;
        const anchors=['resize-start','resize-end'].map((name,i)=>{
            const mark=events.find(e=>e.name===name && e.cat.includes('user_timing'));
            if(!mark) throw Error('No clock marker '+name);
            return mark.ts/1000-(i?last:first);
        });
        console.log('Clock origins (ms)',anchors);
        if(Math.abs(anchors[1]-anchors[0])>0.25) throw Error('Monotonic clock drift');
        if(nativeWindow) for(const write of traces.window.writes) write.requested-=(anchors[0]+anchors[1])/2;
        const dir=output??process.env.DETAIL_DIR??'.';
        writeFileSync(dir+'/clock.json',JSON.stringify(anchors));
        if(detail) writeFileSync(dir+'/trace.json',JSON.stringify(events));
    }
    if(process.env.TRACE_FILE) writeFileSync(process.env.TRACE_FILE,JSON.stringify(traces));
    if(errors.length) throw errors[0];
} finally {await browser.close()}

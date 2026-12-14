#!/usr/bin/env node
import {readFile,writeFile} from 'node:fs/promises';
import {resolve,join} from 'node:path';
import {pathToFileURL} from 'node:url';
import {parseArgs} from 'node:util';
import {openWindow} from './host.mjs';
const {values:{capture,driver,reduced,perf},positionals}=parseArgs({
    options:{perf:{type:'boolean'},capture:{type:'string'},driver:{type:'string'},reduced:{type:'boolean'}},allowPositionals:true
});
if(!driver || positionals.length!==1) throw Error('run.mjs SITE --driver FILE [--reduced] [--perf] [--capture PNG]');
const site=resolve(positionals[0]);
const {openPlanProgram}=await import(pathToFileURL(join(site,'enki.mjs')));
const program=await openPlanProgram({pin:await readFile(join(site,'site.pin.json')),wasm:await readFile(join(site,'wisp.wasm'))});
const meter=perf?(await import('../../petafab-perf/meter.mjs')).createMeter():null;
let lastReport=performance.now();
function report() {
    const {history,...stats}=meter.sample();
    console.log(JSON.stringify({type:'stage',unit:'us',...stats}));
    lastReport=performance.now();
}
const win=await openWindow({program,observer:meter?.observer,assets:join(site,'assets'),driver,reduced:!!capture || reduced,hidden:!!capture});
let peer;
try {
    console.log(win.backend===win.renderer?win.backend:win.backend+' ('+win.renderer+')');
    if(win.fallback) console.warn('Using the static background.',win.fallback);
    if(capture) await writeFile(capture,win.frame(1,true).toBuffer('image/png'));
    else {
        win.frame();
        if(process.env.PETAFAB_LIVE) peer=await (await import('../../petafab-live/native.mjs')).pair(win,driver);
        while(win.pump()) {
            peer?.drain();
            if(meter && performance.now()-lastReport>=1000) report();
        }
    }
} finally {
    if(peer) await peer.close();
    win.close();
    if(meter) report();
}

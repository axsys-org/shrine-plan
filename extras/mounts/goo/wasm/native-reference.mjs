// Optional comparison only. Follow the projected Foil page and usable width.
// The Rust clients own their controls and never receive application input.
import {fileURLToPath} from "node:url";
import {createInterface} from "node:readline";
import {spawn} from 'node:child_process';
import {access,readFile} from 'node:fs/promises';
import {constants} from 'node:fs';
import {join,resolve} from 'node:path';

export async function openComparison(root,options) {
    const bin=join(root,'.check/gpui-kit-target/release');
    const base=resolve(options.reference||join(bin,'goobase-reference'));
    const styled=resolve(options['component-reference']||join(bin,'gpui-component-story'));
    const baseArgs=options['reference-base-root']?['--base-root']:[];
    const start=options.page.split('/')[0]==='component'?styled:base;
    await access(start,constants.X_OK).catch(()=>{
        const flag=start===styled?'--styled-reference':'--reference';
        throw Error('Build the comparison executable with scripts/bench-gpui-input/build.sh '+flag+' or supply its path ('+start+')');
    });
    const {components}=JSON.parse(await readFile(new URL('../gallery/component-catalog.json',import.meta.url)));
    let child,key,last,stopped;
    function stopChild() {
        if (!child) return;
        const previous=child;
        child=undefined;
        previous.stdin?.end();
        previous.kill();
        const timeout=setTimeout(()=>previous.kill('SIGKILL'),1200);
        previous.once('close',()=>clearTimeout(timeout));
    }
    function follow(pageName,scope,width) {
        if (stopped) return;
        const [,family,slug]=pageName.split('/');
        const isStyled=family==='component' || scope==='Styled';
        const story=isStyled && (slug?components[slug]?.storyName:'Introduction');
        // A few styled routes have no upstream native story. Close any stale
        // reference instead of showing an unrelated component beside them.
        const next=isStyled?story:'base';
        if (next!==key) {
            stopChild();
            key=next;
            last=undefined;
            if (!next) return;
            const proc=spawn(isStyled?styled:base,isStyled?[story]:baseArgs,
                {stdio:[isStyled?'ignore':'pipe','inherit','inherit']});
            child=proc;
            proc.stdin?.on('error',()=>proc.stdin.destroy());
            proc.on('error',error=>console.warn('Comparison unavailable:',error.message));
            proc.once('close',()=>{ if (child===proc) child=undefined; });
        }
        if (!child?.stdin?.writable) return;
        const page=family==='base'?slug:scope==='Base'?'overview':'gallery';
        const line=page+' '+Math.max(1,Math.round(width))+'\n';
        if (line!==last) {
            child.stdin.write(line);
            last=line;
        }
    }
    return {follow,close(){ stopped=true; stopChild(); }};
}

// Only opt-in comparison launches Node. This pipe carries route and width
// changes, never scene contents, draft values or input events.
if(process.argv[1]===fileURLToPath(import.meta.url)){
    const [root,page,reference,component,base]=process.argv.slice(2);
    const comparison=await openComparison(root,{page,reference,'component-reference':component,'reference-base-root':!!base});
    try {
        for await(const line of createInterface({input:process.stdin})){
            const [name,scope,width]=line.split(' ');
            comparison.follow(name,scope,Number(width));
        }
    } finally {comparison.close();}
}

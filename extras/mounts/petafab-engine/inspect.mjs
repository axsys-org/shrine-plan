// Work with verified pin objects only. Local comparisons never call the program.
import {existsSync,readFileSync,realpathSync,statSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';
import {openPlanProgram} from '../goo/wasm/plan.mjs';

function metadata(program,path) {
    const {hash,kind,arity,count}=program.inspectPin(path);
    return {hash,kind,arity,count};
}

// Trace the first ordinal that differs, skipping identical subgraphs by hash.
// Different shapes stop at the last comparable parent.
export function firstDifference(left,right) {
    const path=[];
    if(left.pin===right.pin) return null;
    for(;;) {
        const a=metadata(left,path),b=metadata(right,path);
        const at=reason=>({path,reason,left:a,right:b});
        if(a.kind!==b.kind || a.arity!==b.arity || a.count!==b.count) return at('shape');
        if(path.length===256) return at('depth limit');
        let next=-1;
        for(let start=0;start<a.count;start+=32) {
            const other=right.inspectPin(path,start).parts;
            const i=left.inspectPin(path,start).parts.findIndex((hash,j)=>hash!==other[j]);
            if(i>=0){next=start+i;break;}
        }
        if(next===-1) return at('body');
        path.push(next);
    }
}

async function inspect(paths) {
    if(!paths.length || paths.length>2) throw Error('Usage: node inspect.mjs SITE_OR_PIN [OTHER_SITE_OR_PIN]');
    const wasm=readFileSync(new URL('wisp.wasm',import.meta.url)),programs=[];
    try {
        for(const input of paths) {
            let file=input;
            if(statSync(input).isDirectory()) {
                file=join(input,'site.pin.json');
                if(!existsSync(file)) file=join(input,'wasm/checkbox.pin.json');
            }
            programs.push(await openPlanProgram({wasm,pin:readFileSync(file)}));
        }
        const [left,right]=programs;
        const output={entry:left.entry,...metadata(left,[])};
        if(right) {
            output.other={entry:right.entry,...metadata(right,[])};
            output.firstDifference=firstDifference(left,right);
            if(output.firstDifference) process.exitCode=1;
        }
        console.log(JSON.stringify(output,null,2));
    } finally {for(const program of programs) program.close();}
}
if(process.argv[1] && realpathSync(process.argv[1])===fileURLToPath(import.meta.url))
    await inspect(process.argv.slice(2));

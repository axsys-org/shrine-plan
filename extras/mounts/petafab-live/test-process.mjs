import {spawn} from 'node:child_process';
import {once} from 'node:events';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
export const root=fileURLToPath(new URL('../../../',import.meta.url));
export const children=[];
export function run(exe,args,env={}) {
    const child=spawn(exe,args,{cwd:root,env:{...process.env,...env},detached:true,stdio:['pipe','pipe','pipe']});
    const ended=once(child,'exit');
    children.push(async()=>{
        if(child.exitCode===null && child.signalCode===null) process.kill(-child.pid,'SIGINT');
        await ended;
    });
    let output='';
    child.stdout.setEncoding('utf8');
    child.stdout.on('data',data=>{output+=data;});
    child.stderr.on('data',data=>process.stderr.write(data));
    async function until(regex,timeout=30000){
        const start=Date.now();
        for(;;){
            const match=regex.exec(output);
            if(match){
                const current=output.slice(0,match.index);
                output=output.slice(match.index+match[0].length);
                return [current,...match.slice(1)];
            }
            if(child.exitCode!==null || child.signalCode || Date.now()-start>timeout)
                throw Error(exe+' stopped or timed out, tail '+output.slice(-900).replace(/#live=\w+/g,'#live=…'));
            await new Promise(resolve=>setTimeout(resolve,15));
        }
    }
    return {child,until,ended,stop:children.at(-1)};
}

export async function prompt(grant){
    const repl=run('x/eden-foil',['--mount','petafab-live','--repl'],{EDEN_PEER_FILE:grant});
    const [startup]=await repl.until(/(?:^|\n)> $/,240000);
    assert.doesNotMatch(startup,/HTTP foot listening/);
    async function evaluate(expr){
        repl.child.stdin.write(expr+'\n');
        const [result]=await repl.until(/(?:^|\n)> $/);
        console.log(expr,'=>',result.slice(-480));
        return result.trim();
    }
    return {repl,evaluate};
}

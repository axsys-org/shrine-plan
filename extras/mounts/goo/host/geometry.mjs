// Lower only the closed scalar vocabulary emitted by goo_app/geometry.
// No app-supplied source or identifiers enter the compiler. Check the pin's
// exact kernel bytes at load so a mismatched native package fails closed.
import {readFileSync} from 'node:fs';
import {createHash} from 'node:crypto';
import {openPlanProgram} from '../wasm/enki.mjs';
const [file,engine]=process.argv.slice(2);
const pin=await openPlanProgram({pin:readFileSync(file),wasm:readFileSync(engine)});
const {code}=JSON.parse(pin.project('','place','','','',''));
pin.close();
const bytes=Uint8Array.from(code);
const wasm=new WebAssembly.Module(bytes);
if(WebAssembly.Module.imports(wasm).length) throw Error('Expected closed geometry');
const names=WebAssembly.Module.exports(wasm).map(x=>x.name);
const shapes={index:[5,7],limits:[3,2],cut:[4,2],visible:[5,1],axis:[7,2],arrow:[7,2]};
if(names.join()!==Object.keys(shapes).join())throw Error('Unexpected geometry ABI');
let pos=8;
function nat(){
    let n=0;
    for(let shift=0;shift<28;shift+=7){
        const b=bytes[pos++];
        n+=(b&127)<<shift;
        if(b<128) return n;
    }
    throw Error('Invalid geometry length');
}
while(bytes[pos++]!==10){const size=nat();pos+=size;}
if(nat()!==bytes.length-pos||nat()!==names.length)throw Error('Invalid kernel count');
console.log('namespace placement {');
console.log('constexpr char hash[]="'+createHash('sha256').update(bytes).digest('hex')+'";');
for(const name of names){
    const [args,results]=shapes[name];
    const size=nat(),end=pos+size;
    if(nat()!==0)throw Error('Expected expression');
    const stack=[];
    const binary=op=>{const b=stack.pop(),a=stack.pop();return '('+a+op+b+')';};
    while(pos<end-1){
        const op=bytes[pos++];
        switch(op){
            case 32: stack.push('x'+nat());break;
            case 65: stack.push(nat()+'.0');break;
            case 183: break;
            case 99: stack.push(binary('<'));break;
            case 27:{const c=stack.pop(),b=stack.pop(),a=stack.pop();stack.push('('+c+'?'+a+':'+b+')');break;}
            case 155: case 156:stack.push((op===155?'ceil':'floor')+'('+stack.pop()+')');break;
            case 160: case 161: case 162: case 163:stack.push(binary('+-*/'[op-160]));break;
            case 164: case 165:stack.push('std::'+(op===164?'min':'max')+binary(','));break;
            default:throw Error('Unsupported geometry opcode '+op);
        }
    }
    if(bytes[pos++]!==11||stack.length!==results)throw Error('Invalid geometry result');
    const parameters=Array.from({length:args},(_,i)=>'double x'+i);
    console.log('inline std::array<double,'+results+'> '+name+'('+parameters.join()+'){return {'+stack.join()+'};}');
}
console.log('}');

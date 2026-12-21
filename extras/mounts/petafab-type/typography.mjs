// Preload the browser fonts and HarfBuzz once, then shape synchronously.
// Glyph metrics use thousandths of an em.
import * as hb from './type/index.mjs';
import bidiFactory from './type/bidi.mjs';

const bidi=bidiFactory();
const segmenter=new Intl.Segmenter('und',{granularity:'grapheme'});
const utf8=new TextEncoder();

async function load(assets,file) {
    if(assets instanceof URL) {
        const response=await fetch(new URL('type/'+file+'.ttf',assets));
        if(!response.ok) throw Error(file+' font unavailable ('+response.status+')');
        return await response.arrayBuffer();
    }
    const {readFile}=await import('node:fs/promises');
    const data=await readFile(assets+'/type/'+file+'.ttf');
    return data.buffer.slice(data.byteOffset,data.byteOffset+data.byteLength);
}

// Compile Unicode tests once. The pin supplies the asset names, order and
// script preferences. Asset keys are leaf names even in a filesystem host.
function cascade({faces=[],fallback=[],preferred={},replacement}={}) {
    const key=s=>typeof s==='string' && /^[a-zA-Z0-9_-]+$/.test(s);
    const names=new Set();
    for(const {id,asset} of faces) {
        if(!key(id)||!key(asset)||names.has(id)) throw Error('Invalid font declaration: '+id);
        names.add(id);
    }
    if(!Array.isArray(fallback)||!fallback.length ||
       ![replacement,...fallback,...Object.values(preferred)].every(id=>names.has(id)))
        throw Error('Invalid font cascade');
    const scripts=Object.entries(preferred).map(([script,name])=>{
        if(!/^[A-Za-z_]+$/.test(script)) throw Error('Invalid font script: '+script);
        const pattern=script==='Emoji'?/\p{Emoji_Presentation}|\uFE0F/u:new RegExp('\\p{Script='+script+'}','u');
        return {pattern,name};
    });
    return {files:faces,order:[...fallback],scripts,replacement};
}

// Split a logical line into shaping runs. The embedding levels come from the
// complete paragraph so a soft wrap inside an RTL run keeps its direction.
function runsOf(clusters,begin,end) {
    const runs=[];
    let last;
    for(let i=begin;i<end;i++){
        const {face,level}=clusters[i];
        if(!last || last.face!==face || last.level!==level) {
            last={face,level,begin:i};
            runs.push(last);
        }
        last.end=i+1;
    }
    return runs;
}

// UAX #9 L2 at run granularity. HarfBuzz already returns glyphs within each
// directed run in visual order, including mirrored punctuation.
function visualOrder(runs) {
    let max=0;
    for(const r of runs) max=Math.max(max,r.level);
    for(let level=max;level>0;level--) {
        let i=0;
        while(i<runs.length) {
            if(runs[i].level<level){i++;continue;}
            const first=i++;
            while(i<runs.length && runs[i].level>=level) i++;
            for(let l=first,r=i-1;l<r;l++,r--) [runs[l],runs[r]]=[runs[r],runs[l]];
        }
    }
    return runs;
}

export async function openTypography(assets,fontSet) {
    const {files,order,scripts,replacement}=cascade(fontSet);
    const faces=new Map(),loaded=new Map();
    await Promise.all([...new Set(files.map(f=>f.asset))].map(async file=>{
        const face=new hb.Face(new hb.Blob(await load(assets,file)));
        if(!face.collectUnicodes().length) throw Error('No Unicode coverage in '+file);
        loaded.set(file,face);
    }));
    // Keep variations immutable per name. Outlines and shape results can
    // share the existing face-id keys, even when the font bytes are shared.
    for(const {id,asset,axes={}} of files) {
        const face=loaded.get(asset),font=new hb.Font(face);
        const limits=face.getAxisInfos();
        const settings=Object.entries(axes).map(([tag,value])=>{
            const range=limits[tag];
            if(!Object.hasOwn(limits,tag)||!Number.isFinite(value)||value<range.min||value>range.max)
                throw Error('Invalid variation '+id+'.'+tag+'='+value);
            return new hb.Variation(tag,value);
        });
        if(settings.length) font.setVariations(settings);
        font.setScale(1000,1000);
        faces.set(id,font);
    }
    if(!faces.get(replacement).nominalGlyph(0xfffd)) throw Error('Missing replacement glyph in '+replacement);
    const choices=new Map(),cache=new Map();
    const buffer=new hb.Buffer();
    let breakPolicy,breaking=false;
    function cutsFor(clusters,begin,end,width,px) {
        if(!width || end-begin<2) return [];
        const advances=clusters.slice(begin,end).map(c=>Math.round(1000*c.advance));
        if(advances.reduce((n,a)=>n+a,0)*px<=width*1000000) return [];
        if(!breakPolicy) throw Error('A wrapped line needs a Foil typeset/breaks provider');
        if(breaking) throw Error('Recursive typography callback');
        let cuts;
        breaking=true;
        try {cuts=breakPolicy([width,px,...advances].join('|'));}
        finally {breaking=false;}
        if(!Array.isArray(cuts) || cuts.some((cut,i)=>!Number.isInteger(cut) ||
            cut<=(cuts[i-1]??0) || cut>=advances.length))
            throw Error('Invalid Foil text breaks');
        return cuts;
    }
    function choose(segment,base) {
        const id=base+'|'+segment;
        if(choices.has(id)) return choices.get(id);
        const letters=[...segment].filter(c=>!(/\p{Default_Ignorable_Code_Point}/u.test(c)));
        const preferred=scripts.find(s=>s.pattern.test(segment))?.name;
        const covers=name=>letters.every(c=>faces.get(name).nominalGlyph(c.codePointAt(0)));
        const chosen=preferred && covers(preferred)?preferred:covers(base)?base:order.find(covers);
        if(choices.size>=2048) choices.clear();
        choices.set(id,chosen);
        return chosen;
    }
    // Shape by whole font and direction runs. A ligature can span more than
    // one grapheme, so share its advance among the logical insertion stops.
    function shapeRun(text,clusters,run) {
        const {begin,end,level,face}=run;
        const start=clusters[begin].index;
        const limit=clusters[end-1].end;
        buffer.reset();
        buffer.addText(text.slice(start,limit));
        buffer.setDirection(level%2?hb.Direction.RTL:hb.Direction.LTR);
        buffer.guessSegmentProperties();
        hb.shape(faces.get(face),buffer);
        const glyphs=buffer.getGlyphInfosAndPositions();
        // HarfBuzz can return multiple clusters within one grapheme (Indic
        // conjuncts). Accumulate each glyph in the enclosing grapheme first.
        const sums=[];
        let width=0,index=begin;
        for(let j=0;j<glyphs.length;j++) {
            const g=glyphs[level%2?glyphs.length-1-j:j];
            while(index+1<end && clusters[index+1].index<=start+g.cluster) index++;
            sums[index-begin]=(sums[index-begin]??0)+g.xAdvance;
            width+=g.xAdvance;
        }
        let i=begin;
        while(i<end) {
            const first=i++;
            const advance=sums[first-begin]??0;
            while(i<end && sums[i-begin]===undefined) i++;
            for(let j=first;j<i;j++) clusters[j].advance=advance/(i-first);
        }
        return {...run,glyphs,width};
    }
    function shape(spec) {
        if(!faces.size) throw Error('Typography closed');
        const {text,px,face=order[0],width=0}=spec;
        if(typeof text!=='string'||!Number.isFinite(px)||px<=0||!Number.isFinite(width)||width<0||!faces.has(face))
            throw Error('Invalid shape request');
        const id=[face,px,width,text].join('|');
        if(cache.has(id)) return cache.get(id);
        const glyphs=[],gaps=[],spans=[],lines=[],missing=[];
        let byte=0;
        function line(clusters,begin,end,runs) {
            const line=lines.length;
            let x=0;
            for(const run of visualOrder(runs)) {
                const rtl=run.level%2;
                let edge=x+(rtl?run.width:0);
                for(let j=run.begin;j<run.end;j++) {
                    const c=clusters[j];
                    c.left=edge;
                    c.right=edge+=rtl?-c.advance:c.advance;
                }
                let pen=x;
                for(const g of run.glyphs) {
                    glyphs.push({face:run.face,id:g.codepoint,x:pen+g.xOffset,y:-g.yOffset,line});
                    pen+=g.xAdvance;
                }
                x+=run.width;
            }
            const logical=em=>Math.round(em*px/1000);
            for(let i=begin;i<end;i++) {
                const c=clusters[i];
                const from=logical(c.left),to=logical(c.right);
                gaps.push({byte:c.byte,x:from,line});
                spans.push({start:c.byte,end:c.next,x:Math.min(from,to),w:Math.abs(from-to),line,rtl:!!(c.level%2)});
            }
            // A soft wrap owns its ambiguous insertion point on the next line.
            if(end===clusters.length) gaps.push({byte,x:end?logical(clusters[end-1].right):0,line});
            lines.push({width:logical(x),start:clusters[begin]?.byte??byte,end:clusters[end-1]?.next??byte});
        }
        function paragraph(value) {
            const {levels}=bidi.getEmbeddingLevels(value);
            const clusters=[];
            let display='';
            for(const {index,segment} of segmenter.segment(value)) {
                const next=byte+utf8.encode(segment).length;
                const chosen=choose(segment,face);
                // Some fonts ship a blank .notdef. Use one visible replacement
                // per unsupported grapheme, retaining the original byte range.
                const start=display.length;
                if(!chosen) missing.push({start:byte,end:next});
                display+=chosen?segment:'\uFFFD';
                clusters.push({byte,next,index:start,end:display.length,face:chosen??replacement,level:levels[index]});
                byte=next;
            }
            // Foil owns the soft-break policy. Reshape each cut in isolation
            // because contextual forms and ligatures may change at an edge.
            const pending=[[0,clusters.length]];
            while(pending.length) {
                const [begin,end]=pending.pop();
                const runs=runsOf(clusters,begin,end).map(r=>shapeRun(display,clusters,r));
                const cuts=cutsFor(clusters,begin,end,width,px);
                if(!cuts.length) {
                    line(clusters,begin,end,runs);
                    continue;
                }
                let stop=end;
                for(let i=cuts.length-1;i>=0;i--) {
                    const cut=begin+cuts[i];
                    pending.push([cut,stop]);
                    stop=cut;
                }
                pending.push([begin,stop]);
            }
        }
        let start=0;
        for(const match of text.matchAll(/\r\n|[\n\r\u2028\u2029]/g)){
            paragraph(text.slice(start,match.index));
            byte+=utf8.encode(match[0]).length;
            start=match.index+match[0].length;
        }
        paragraph(text.slice(start));
        const result={glyphs,gaps,lines,spans,missing};
        if(cache.size>=48) cache.delete(cache.keys().next().value);
        cache.set(id,result);
        return result;
    }
    return {
        address:'/io/text/shape/harfbuzz',
        shape,
        setBreaker(fn){breakPolicy=fn;cache.clear();},
        measure(spec){return shape(spec).gaps.map(({byte,x,line})=>[byte,x,line].join(',')).join('|');},
        outline(face,glyph){return faces.get(face).glyphToPath(glyph);},
        close(){breakPolicy=undefined;cache.clear();choices.clear();faces.clear();}
    };
}

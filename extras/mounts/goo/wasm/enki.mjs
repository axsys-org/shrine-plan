import {openPlanProgram as openPin} from './plan.mjs';
import {geometry} from './scroll-scene.mjs';
import {createStage} from './core.mjs';

export const galleryEntry = 'goo_stage/program';

export async function openPlanProgram(assets) {
  const program=await openPin(assets);
  if(program.entry===galleryEntry) {
    // A read-only oracle for differential tests and captured export chunks.
    program.project=(token,op,id,value,width,height)=>
      program.query(token,'project',op,id,value,'1',width,height,'');
  }
  return program;
}

// Materialize the pin's immutable postings once per scope. Foil enumerates
// the terms, their display order, aliases, and the layout for each hit count.
export function openRecords({fold,rows,slices},kernel) {
  // Index declared spans only. Keeping it outside the viewport model also
  // avoids cloning the keyword bank on every Worker response.
  const bank=new Map(rows.map(({nodes,keys})=>[nodes[0].id,{
    keys, nodes:nodes.map(({text,...props})=>({text,props}))
  }]));
  const scopes=new Map();
  return {layout:kernel.index,lookup(plan,scope) {
    if (!scopes.has(scope)) {
      const index=new Map();
      for(const id of plan.rows) {
        const {nodes,keys}=bank.get(id);
        for(const word of keys) for(const [start,end] of slices) {
          if (end>word.length) break;
          const term=word.slice(start,end);
          const hits=index.get(term);
          if(!hits) index.set(term,[nodes]);
          else if(hits.at(-1)!==nodes) hits.push(nodes);
        }
      }
      scopes.set(scope,index);
    }
    const index=scopes.get(scope);
    return value=>{
      let key='';
      for(const c of value) key+=fold[c]??c;
      return index.get(key)??[];
    };
  }};
}

// Bind visible templates using the same Foil kernel for typing and scrolling.
// The worker can give the browser this small program alongside the first model.
export function bindFilter(model,records) {
  const {scene,plan,start}=model;
  const pane=scene.items[start-1];
  const find=records.lookup(plan,pane.filterScope);
  const {field,count,parts,columns,pitch,capacity}=plan;
  const fixed=scene.items.slice(0,start);
  const input=fixed.findIndex(n=>n.id===field);
  const counter=fixed.findIndex(n=>n.id===count);
  const base={...scene};
  delete base.focusTarget;
  function link(items,template,i) {
    const [id,label]=plan.links[i];
    items.push({...template[0],id,bindingId:id},{...template[1],id:label});
  }
  return {
    model, field, binding:fixed[input].bindingId,pane:pane.id,scroll:pane.bindingId,
    apply(value,requested=0) {
      if(!value && !requested) return base;
      const hits=find(value);
      const [offset,maxOffset,first,length,shift,page,pages]=records.layout(requested,hits.length,columns,pitch,pane.h);
      const items=fixed.slice();
      items[input]={...fixed[input],value};
      const label=fixed[counter];
      items[counter]={...label};
      if(scene.display) items[counter].caption=String(hits.length);
      if(label.lines) items[counter].lines=[{...label.lines[0],text:String(hits.length)}];
      items[start-1]={...pane,offset,maxOffset};
      for(let i=0;i<length;i++) {
        // A partially visible trailing row reuses the first row's templates.
        const extra=i>=capacity;
        const dy=(extra?pane.h:0)-shift;
        let slot=start+(extra?i-capacity:i)*parts.length;
        const nodes=hits[first+i];
        for(const part of parts) {
          const template=scene.items[slot++];
          const {text,props}=nodes[part];
          const node={...template,...props};
          if(dy) {node.y+=dy;if(scene.display) node.moved=true;}
          if(scene.display && text!==undefined) node.caption=text;
          if(template.lines?.length && (text!==undefined || dy)) {
            const line=template.lines[0];
            node.lines=[{...line,text:text??line.text,baseline:line.baseline+dy}];
          }
          items.push(node);
        }
      }
      if (!length) items.push(plan.empty);
      if (page) link(items,plan.previous,page-1);
      if (page+1<pages) link(items,plan.next,page+1);
      return {...base,items};
    }
  };
}

export function createGalleryInstance(program, story = 'files', observer, page) {
  if (program.entry !== galleryEntry) throw new Error('Rebuild the Foil gallery for ' + galleryEntry);
  // The caller owns the loaded bundle and can create multiple live sessions.
  const stage=createStage({...program,close(){}},observer);
  let w,h;
  let bank,records,filter,cached,query;
  const pending=new Map();
  const filterBank=()=>bank??=program.project('','filter-records','','','','');
  function prepare(viewport,op='view',id='',value='') {
    if (filter && filter.model.scene.width===viewport.width && filter.model.scene.height===viewport.height) {
      // Search resets paging. Preserve only the latest search and subsequent
      // absolute scroll before the next reducer action or viewport change.
      if (op==='input' && id===filter.binding) {
        query=value;
        pending.clear();
        pending.set(op,{id,value});
        return filter.apply(query);
      }
      if(op==='scroll' && id===filter.scroll && /^\d+$/.test(value)) {
        pending.set(op,{id,value});
        return filter.apply(query,Number(value));
      }
    }
    const scene=dispatch(op,id,value,viewport).scene;
    const pane=scene.items.find(n=>n.kind==='scroll-pane' && (n.retainedFilter || n.filterScope!==undefined));
    if (pane?.retainedFilter) {
      records??=openRecords(filterBank(),geometry(program.project));
      const plan=pane.retainedFilter;
      delete pane.retainedFilter;
      filter=bindFilter({scene,plan,start:scene.items.indexOf(pane)+1},records);
      cached={scope:pane.filterScope,id:pane.id,filter};
    } else if (pane && pane.filterScope===cached?.scope && pane.id===cached.id &&
               scene.width===cached.filter.model.scene.width && scene.height===cached.filter.model.scene.height) {
      // A query resets paging. Back and scroll can reuse the first page's
      // slots, but only for the same Foil scope and layout.
      filter=cached.filter;
    }
    if(filter) query=scene.items.find(n=>n.id===filter.field).value;
    return scene;
  }
  function dispatch(op, id = '', value = '', viewport) {
    filter=undefined;
    for (const [event,detail] of pending) {
      pending.delete(event);
      stage.dispatch({op:event,target:detail.id,key:detail.value,device:'projection'},performance.now());
    }
    const now=performance.now();
    const device=viewport?'binding':'projection';
    const first=!stage.state;
    let packet;
    if(first || (viewport && (w!==viewport.width || h!==viewport.height))) {
      w=viewport?.width??1;
      h=viewport?.height??1;
      packet=stage.resize(w,h,now,{target:story,device,key:first && story==='catalog' ? page || '' : ''});
      if(first && story==='catalog' && page?.includes('/') && packet.page!=='catalog/'+page)
        throw Error('Unknown Foil catalog route: '+page);
    }
    if(!packet || (op!=='view' && !(first && op==='open-'+story)))
      packet=stage.dispatch({op,target:id,key:value,device},now);
    const {token,...result}=packet;
    if(!Array.isArray(viewport?result.items:result.controls)) throw Error('Unexpected Foil projection');
    return viewport?{scene:result}:result;
  }
  return {
    pin: program.pin,stage,project: program.project,
    dependencies:program.frame && ((mode='')=>stage.query(stage.state.token,'@dependencies','','','','','','',mode)),
    filterModel: () => filter?.model, filterBank,
    fileChunks(binding,count) {
      const captured=stage.state.token;
      return (function*() {
        for (let i=0;i<count;i++) {
          const row=program.project(captured,'file-chunk',binding,String(i),'','');
          if (typeof row.fileText!=='string') throw Error('Missing prepared export chunk '+i);
          yield row.fileText;
        }
      })();
    },
    commitValue: (id,value) => dispatch('input',id,value),
    view: () => dispatch('view'),
    prepare,
    activate: id => dispatch('activate', id),
    set: (id, checked) => {
      if (typeof checked !== 'boolean') throw new TypeError('Expected a boolean checkbox value');
      return dispatch('input', id, String(checked));
    },
  };
}

export async function openGalleryRuntime(assets) {
  const program = await openPlanProgram(assets);
  try {
    return {...createGalleryInstance(program, assets.story, assets.observer, assets.page), close: program.close};
  } catch(error) {
    program.close();
    throw error;
  }
}

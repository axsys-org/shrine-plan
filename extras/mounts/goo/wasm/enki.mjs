import {openPlanProgram as openPin} from './plan.mjs';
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

export function createGalleryInstance(program, story = 'files', observer, page) {
  if (program.entry !== galleryEntry) throw new Error('Rebuild the Foil gallery for ' + galleryEntry);
  // The caller owns the loaded bundle and can create multiple live sessions.
  const stage=createStage({...program,close(){}},observer);
  let w,h;
  function prepare(viewport,op='view',id='',value='') {
    return dispatch(op,id,value,viewport).scene;
  }
  function dispatch(op, id = '', value = '', viewport) {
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

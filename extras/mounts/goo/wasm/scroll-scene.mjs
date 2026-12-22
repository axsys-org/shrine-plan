// The gallery pin ships a closed Wasm module compiled by goo_app/geometry.
// Host code resolves object references once, then moves paint and hit records
// together using the Foil placement functions. No evaluator call on a scroll.
const kernels=new WeakMap();
export function instantiateGeometry({code,...spec}) {
    if (!code) throw Error('Missing Foil geometry. Rebuild the gallery with wasm/build-gallery.');
    const module=new WebAssembly.Module(Uint8Array.from(code));
    return {module,...spec,...new WebAssembly.Instance(module).exports};
}
export function geometry(project) {
    if (!kernels.has(project))
        kernels.set(project,instantiateGeometry(project('','place','','','','')));
    return kernels.get(project);
}

function intersection(g,a,b) {
    const [x,w]=g.cut(a.x,a.w,b.x,b.w);
    const [y,h]=g.cut(a.y,a.h,b.y,b.h);
    return {x,y,w,h};
}

function transform(g,n,p) {
    if (!p) return null;
    const {dx,dy,x,y,w,h,edgeX,edgeY,anchor,clip}=p;
    const result={...n,x:n.x+dx,y:n.y+dy};
    if(n.paintAt!==undefined) result.moved=true;
    if (n.arrowStep!==undefined) {
        [result.x,result.w]=g.arrow(anchor.x,anchor.w,x,w,edgeX,n.arrowStep,n.arrowSteps);
        [result.y,result.h]=g.arrow(anchor.y,anchor.h,y,h,edgeY,n.arrowStep,n.arrowSteps);
    }
    if (n.clip) result.clip={...n.clip,x:n.clip.x+dx,y:n.clip.y+dy};
    if (clip) result.clip=result.clip?intersection(g,result.clip,clip):clip;
    if (n.lines) result.lines=n.lines.map(line=>({...line,x:line.x+dx,baseline:line.baseline+dy}));
    return result;
}

function overlays(g,source,markers) {
    const byId=new Map(source.items.map(n=>[n.id,n]));
    const viewport={x:g.inset,y:g.inset,w:Math.max(0,source.width-2*g.inset),h:Math.max(0,source.height-2*g.inset)};
    const boxes=markers.map(n=>({n,anchor:byId.get(n.anchorId),boundary:byId.get(n.boundaryId),
        modes:g.placements[n.placement]??g.placements[g.defaultPlacement]}));
    return offset=>{
        const panels=new Map();
        const moved=n=>!n?null:n.overlayPanel?transform(g,n,panels.get(n.overlayPanel)):
            n.fixed||n.modal?n:{...n,y:n.y-offset};
        // Each submenu can anchor to a positioned child of an earlier panel.
        for (const box of boxes) {
            const {n,modes}=box;
            const anchor=moved(box.anchor), boundary=moved(box.boundary);
            if (!anchor || (n.boundaryId && !boundary)) continue;
            let area=viewport;
            if (boundary) {
                const view=source.contentViewport;
                const [x,w]=g.boundary(boundary.x,boundary.w,view.x,view.w,source.width,g.inset);
                const [y,h]=g.boundary(boundary.y,boundary.h,view.y,view.h,source.height,g.inset);
                area={x,y,w,h};
            }
            if (!area.w || !area.h) continue;
            const gap=n.gap??g.gap;
            const [x,edgeX]=g.axis(anchor.x,anchor.w,n.w,area.x,area.w,gap,modes[0]);
            const [y,edgeY]=g.axis(anchor.y,anchor.h,n.h,area.y,area.h,gap,modes[1]);
            panels.set(n.id,{x,y,w:n.w,h:n.h,edgeX,edgeY,dx:x-n.x,dy:y-n.y,anchor,clip:boundary?area:null});
        }
        return panels;
    };
}

// Attach placement to the projected order, outside the serializable scene.
// Only a fixed prefix followed by one moving layer can use a single offset.
const layers=new WeakMap();
export const scrollLayer=items=>layers.get(items);

function retain(g,source) {
    const view=source.contentViewport;
    const fixed=n=>n.fixed || n.modal || n.interaction===g.dismiss || n.id?.startsWith(g.rail);
    // Hoist fixed header paint out of the hot loop and share scissor
    // intersections between siblings with the same local clip.
    const markers=[],nodes=[],rail=[];
    let clipGroup;
    let bottom=view.y;
    for (const n of source.items) {
        if(n.kind===g.marker) { markers.push(n); continue; }
        const moving=!n.overlayPanel && !fixed(n);
        if (!moving && !n.overlayPanel && !nodes.length) { rail.push(n); continue; }
        if (moving) {
            bottom=Math.max(bottom,n.y+n.h);
            const c=n.clip;
            if(c && (!clipGroup || clipGroup.x!==c.x || clipGroup.y!==c.y || clipGroup.w!==c.w || clipGroup.h!==c.h)) {
                clipGroup={...c};
            }
        }
        nodes.push({n:moving && !n.clip?{...n,clip:view}:n,moving,group:n.clip?clipGroup:null});
    }
    const place=markers.length && overlays(g,source,markers);
    const end=view.y+view.h;
    const layer=!markers.length && nodes.every(node=>node.moving) && rail.every(n=>
        n.x+n.w<=view.x || n.x>=view.x+view.w || n.y+n.h<=view.y || n.y>=end)
        ? {first:rail.length,view} : null;
    return requested=>{
        const [offset,maxOffset]=g.limits(requested,bottom,end);
        const panels=place?place(offset):null;
        const items=rail.slice(),scrollPanes=[];
        for (const {n,moving,group} of nodes) {
            if (n.overlayPanel) {
                const item=transform(g,n,panels?.get(n.overlayPanel));
                if(item) items.push(item);
            } else if (!moving) items.push(n);
            else {
                const y=n.y-offset;
                if (group && group.offset!==offset) {
                    group.offset=offset;
                    const {x,y,w,h}=group;
                    group.clip=intersection(g,{x,y:y-offset,w,h},view);
                }
                const clip=group?group.clip:view;
                if(!clip.w || !clip.h || !g.visible(y,n.h,view.y,clip.y,clip.h)) continue;
                const item={...n};
                if(n.paintAt!==undefined) item.moved=true;
                item.y=y;
                item.clip=clip;
                if (offset && n.lines) item.lines=n.lines.map(line=>({...line,baseline:line.baseline-offset}));
                items.push(item);
            }
        }
        const body=maxOffset?{id:g.body,...view,offset,maxOffset,lineStep:g.lineStep}:null;
        if (body) scrollPanes.push(body);
        for (const n of source.scrollPanes||[]) {
            if (n.overlayPanel) {
                const pane=transform(g,n,panels?.get(n.overlayPanel));
                if(pane) scrollPanes.push(pane);
            } else if(fixed(n)) scrollPanes.push(n);
            else {
                const [y,h]=g.cut(n.y-offset,n.h,view.y,view.h);
                if(h) scrollPanes.push({...n,y,h});
            }
        }
        if (layer && body) layers.set(items,{layer,offset});
        return {offset,items,scrollPanes,body};
    };
}

export function createScrollProjection(input) {
    let records,render,previous;
    return (source,requested)=>{
        if (!source.contentViewport) {
            records=render=previous=undefined;
            return {scene:source,offset:0};
        }
        if (source.items!==records) {
            render=retain(input,source);
            records=source.items;
            previous=null;
        }
        if(previous?.offset!==requested) previous=render(requested);
        const {offset,items,scrollPanes,body}=previous;
        return {scene:{...source,items,scrollPanes},offset,body};
    };
}

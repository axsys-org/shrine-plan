// Works with Canvas2D, OffscreenCanvas and Skia. Foil places items and
// selects the type profile. Cache outlines and paths across submissions.
export function vectorLayer({Path2D,shapes=[],images=[],textures=[],type}) {
    const paths=shapes.map(d=>new Path2D(d)), strokes=new Map();
    const outlines=type && new Map();
    function outline(face,id) {
        const key=face+':'+id;
        if(!outlines.has(key)) {
            if(outlines.size>=2048) outlines.clear();
            const d=type.outline(face,id);
            outlines.set(key,d?new Path2D(d):null);
        }
        return outlines.get(key);
    }
    function stroke(d) {
        if(!strokes.has(d)) {
            if(strokes.size>=512) strokes.clear();
            strokes.set(d,new Path2D(d));
        }
        return strokes.get(d);
    }
    return function draw(c,state,plates,w,h,still=false,clearW=w,clearH=h) {
        // Discard the whole previous target, including any unused resize margin.
        c.clearRect(0,0,clearW,clearH);
        if(still && state.still!=null) raster(c,[{kind:'image',texture:state.still,x:0,y:0,w,h}],plates);
        raster(c,state.items,plates,0,state.runs);
    };

    // Accumulate logical x before the canvas converts each glyph position to float.
    // This keeps a translated plate pixel-identical to drawing it at its final x.
    function raster(c,nodes,plates,origin=0,runs) {
        for(const n of nodes) {
            const {y,w,h}=n,x=origin+(n.x??0);
            switch(n.kind) {
            case 'layer':
            case 'plate':
                if (!n.alpha) break;
                c.save();
                c.translate(0,n.dy);
                c.globalAlpha*=n.alpha/1000;
                raster(c,n.items??plates[n.index],plates,origin+(n.dx??0),runs);
                c.restore();
                break;
            case 'glyph-band': {
                if(!type) throw Error('glyph-band requires manifest.typography');
                c.fillStyle=n.fill;
                for(const piece of type.shape(n).spans) {
                    if(piece.start<n.end && piece.end>n.start)
                        c.fillRect(x+piece.x,y+piece.line*n.leading,piece.w,n.thickness);
                }
                break;
            }
            case 'glyphs': {
                if(!type) throw Error('glyphs requires manifest.typography');
                const scale=n.px/1000;
                c.fillStyle=n.fill;
                for(const g of type.shape(n).glyphs) {
                    const path=outline(g.face,g.id);
                    if(!path) continue;
                    c.save();
                    c.translate(x+g.x*scale,y+g.line*n.leading+g.y*scale);
                    c.scale(scale,-scale);
                    c.fill(path);
                    c.restore();
                }
                break;
            }
            case 'instances': {
                // Foil supplies the range and its fixed-point transform. The
                // renderer only submits the selected instances from the buffer.
                const shared=n.run!==undefined;
                const {indices,offsets}=shared?runs[n.run]:n;
                const first=shared?n.first:0,end=shared?first+n.count:indices.length;
                const scale=shared?n.scale:1,shift=shared?n.shift:0;
                c.fillStyle=n.fill;
                for(let i=first;i<end;i++) {
                    c.save();
                    c.translate(x+(scale*offsets[i]-shift)/1000,y);
                    c.scale(n.scale/1000,n.scale/1000);
                    c.fill(paths[indices[i]]);
                    c.restore();
                }
                break;
            }
            case 'group':
                c.fillStyle=n.fill;
                c.fillRect(x,y,w,h);
                break;
            case 'circle':
                c.beginPath();
                c.arc(x,y,w,0,Math.PI*2);
                if(n.fill){c.fillStyle=n.fill;c.fill();}
                if(n.stroke){c.strokeStyle=n.stroke;c.stroke();}
                break;
            case 'path':
                c.save();
                c.translate(x,y);
                c.scale(w/1000,h/1000);
                c.lineCap=c.lineJoin='round';
                c.strokeStyle=n.stroke;
                c.lineWidth=n.weight/10;
                c.stroke(stroke(n.d));
                c.restore();
                break;
            case 'gradient': {
                const g=c.createLinearGradient(origin+n.ax,n.ay,origin+n.bx,n.by);
                g.addColorStop(0,n.fill);
                g.addColorStop(1,n.end);
                c.fillStyle=g;
                c.fillRect(x,y,w,h);
                break;
            }
            case 'image': {
                const img=images[n.texture], focus=textures[n.texture];
                const scale=Math.max(w/img.width,h/img.height);
                c.drawImage(img,(img.width-w/scale)*(focus.x??50)/100,(img.height-h/scale)*(focus.y??50)/100,
                    w/scale,h/scale,x,y,w,h);
                break;
            }
            default: throw Error('Unknown paint primitive '+n.kind);
            }
        }
    }
}

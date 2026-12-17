// Only host objects cross the WASM boundary. A cord view is borrowed for
// one synchronous import, before another Enki call can move the heap.
typedef __externref_t Ref;
#define HOST(name) __attribute__((import_module("scene"), import_name(#name)))
HOST(value) Ref value(int tag, double number);
HOST(text) Ref cord(const void *s, size_t n);
HOST(put) void put(Ref obj, Ref name, Ref member);
HOST(push) void push(Ref array, Ref child);
HOST(copy) Ref copy(Ref array, unsigned i);
HOST(decimal) Ref decimal(Ref text);
HOST(join) Ref join(Ref left, Ref right);
HOST(failed) Ref failed(void);
#undef HOST

enum { Array, Boolean, Null, Number, Object, Real, String };
static Ref string_ref(pl_val v) {
    return cord(pl_is_nat63(v) ? &v : pl_nat_limb_ptr(pl_ptr(v)), pl_nat_byte_len(v));
}
static bool named(pl_val v, const char *name) {
    size_t n = strlen(name);
    return pl_nat_byte_len(v) == n &&
        !memcmp(pl_is_nat63(v) ? &v : pl_nat_limb_ptr(pl_ptr(v)), name, n);
}
#define literal(s) cord(s, sizeof(s)-1)
#define GOO_FIELDS 1
#include "paint-stream.h"
#undef GOO_FIELDS

// A copied command can move without visiting the PLAN fields again. Keep
// only numeric placement, relative to the first projection of this group.
typedef struct { unsigned offset; float x,cx,cy,cw,ch; } Record;

// Group coordinates are local. A table band adds a shared track layout
// to this same transform. Never mutate the retained children to place them.
typedef struct {
    float x, y, start, width;
    pl_val clip, pane, suffix, offsets;
    PaintScope scope;
    PaintMirror line;
    bool grouped;
    Record *record;
} Placement;
enum Context { Plain, Scene, Items, Item, Templates, Lines, Line, RootItems };
static Ref visit(pl_val v, enum Context context, const Placement *at, int mode);
static void children(Ref out, pl_val row, const Placement *at, int mode) {
    for (unsigned i=0; i<goo_count(row); ++i)
        push(out,visit(goo_at(row,i),Item,at,mode));
}

// A retained group owns a byte range and a private array of host values.
// The previous PLAN row stays on Enki's traced stack. No raw PLAN address
// enters the cache. A miss overwrites the slot and dropping a group releases it.
static Ref templates[0];
static struct Span {
    unsigned row, begin, end;
    bool flat;
    unsigned origin;
    // Child command offsets are relative to the group. A longer label
    // earlier in the stream can move the group without changing its bytes.
    Record *records;
    unsigned column, line;
    float x, y, start, width;
} *spans;
// Interleave two sets of spans in the existing externref table. Foil owns
// the mode change. Every replay still checks the original PLAN identity.
static unsigned bank, counts[2], groups, reused, retained;
static uint8_t *parked;
static size_t parked_capacity;
__attribute__((export_name("pin_retained"))) unsigned pin_retained(void) { return retained; }
__attribute__((export_name("pin_reused"))) unsigned pin_reused(void) { return reused; }
static void trim_groups(unsigned which,unsigned keep) {
    for (unsigned i=2*keep+which; i<2*counts[which]; i+=2) {
        free(spans[i].records);
        __builtin_wasm_table_set(templates,i,__builtin_wasm_ref_null_extern());
    }
    counts[which]=keep;
}
static void select_groups(pl_val reply) {
    pl_val alternate=paint_get(paint_row(reply),"paintAlternate");
    pl_val *roots=module.thread->vstack;
    if (!alternate) {
        if (parked || counts[bank^1]) {
            trim_groups(bank^1,0);
            free(parked); parked=NULL; parked_capacity=0;
        }
        roots[3]=0;
    } else if (paint_bool(alternate,0)) {
        bank^=1;
        pl_val saved=roots[0]; roots[0]=roots[3]; roots[3]=saved;
        uint8_t *data=commands; commands=parked; parked=data;
        size_t bytes=capacity; capacity=parked_capacity; parked_capacity=bytes;
    }
}
static unsigned next_span(void) {
    unsigned slot=2*groups + bank;
    ++groups;
    unsigned size=__builtin_wasm_table_size(templates);
    if (slot>=size) {
        if (__builtin_wasm_table_grow(templates,__builtin_wasm_ref_null_extern(),32)==-1) abort();
        size+=32;
        spans=realloc(spans,size*sizeof(*spans));
    } else if (!spans) spans=malloc(size*sizeof(*spans));
    if (!spans) abort();
    return slot;
}

static void replay(struct Span *span) {
    unsigned bytes=span->end-span->begin, begin=used;
    if (bytes) memcpy(append_bytes(bytes),previous_commands+span->begin,bytes);
    span->begin=begin;
    span->end=used;
}

// Root indices address the traced previous reply. Inline labels move
// with their record. A filter can own several different paint offsets,
// so rebuild it on relocation. Only the first span contains defaults.
static void flat_item(Ref out, pl_val item, pl_val previous, unsigned index, const Placement *at) {
    unsigned slot=next_span();
    struct Span *span=spans+slot;
    float edge=at?at->scope.edge:0;
    if (slot<2*counts[bank] && span->x==edge && span->flat && span->row==index &&
        previous && item==goo_at(previous,index) &&
        (span->begin==used || (used && span->begin && !paint_get(paint_row(item),"retainedFilter")))) {
        replay(span);
        ++retained;
    } else {
        unsigned begin=used;
        Ref one=value(Array,0);
        push(one,visit(item,Item,at,1));
        __builtin_wasm_table_set(templates,slot,one);
        if (slot<2*counts[bank]) free(span->records);
        *span=(struct Span){.row=index,.begin=begin,.end=used,.flat=true,.origin=begin,.x=edge};
    }
    Ref node=copy(__builtin_wasm_table_get(templates,slot),0);
    if (span->begin!=span->origin) put(node,literal("paintAt"),value(Number,span->begin));
    push(out,node);
}

static Ref placed_clip(float x, float y, float w, float h) {
    Ref clip=value(Object,0);
    put(clip,literal("x"),value(Number,x)); put(clip,literal("y"),value(Number,y));
    put(clip,literal("w"),value(Number,w)); put(clip,literal("h"),value(Number,h));
    return clip;
}

// An unchanged placement can be returned in a fresh Foil row. These
// entries are signed displacements (sign, magnitude), never paint nodes.
static bool same_offsets(pl_val a, pl_val b) {
    if (a==b) return true;
    if (!a || !b || goo_count(a)!=goo_count(b)) return false;
    for (unsigned i=0;i<goo_count(a);++i) {
        pl_val x=goo_at(a,i), y=goo_at(b,i);
        if (x!=y && (goo_at(x,0)!=goo_at(y,0) || goo_at(x,1)!=goo_at(y,1))) return false;
    }
    return true;
}

static void retained_group(Ref out, pl_val row, Placement p, unsigned index, pl_val old,
                           unsigned column, unsigned line) {
    unsigned slot=next_span();
    struct Span *cached=spans+slot;
    bool hit=false, refit=false, rebind=false;
    if (slot<2*counts[bank] && !cached->flat && (cached->records || (cached->x==p.x && cached->start==p.start)) && cached->y==p.y &&
        cached->width==p.width &&
        (cached->begin==used || (cached->begin && used && cached->records))) {
        PaintRow before=paint_row(goo_at(old,cached->row));
        pl_val shifts=goo_at(paint_get(before,"xOffsets"),0);
        pl_val prior=goo_at(paint_get(before,"children"),0);
        if (cached->column)
            prior=goo_at(goo_at(goo_at(goo_at(prior,cached->column-1),0),cached->line),0);
        hit=row==prior &&
            (!!p.offsets==!!shifts) && (!!p.clip==!!paint_get(before,"clip")) &&
            pl_nat_eq(goo_at(p.pane,0),goo_at(paint_get(before,"pane"),0));
        rebind=hit && !pl_nat_eq(goo_at(p.suffix,0),goo_at(paint_get(before,"bindingSuffix"),0));
        refit=hit && p.offsets && (cached->x!=p.x || !same_offsets(p.offsets,shifts));
    }
    if (!hit) {
        unsigned begin=used;
        Ref batch=value(Array,0);
        if (slot<2*counts[bank]) free(cached->records);
        Record *records=malloc(goo_count(row)*sizeof *records);
        for (unsigned i=0;i<goo_count(row);++i) {
            pl_val child=goo_at(row,i);
            // A nested filter owns additional command offsets.
            if (records && paint_get(paint_row(child),"retainedFilter")) {
                free(records);
                records=NULL;
            }
            p.record=records?records+i:NULL;
            if (p.record) p.record->offset=used-begin;
            push(batch,visit(child,Item,&p,1));
        }
        __builtin_wasm_table_set(templates,slot,batch);
        *cached=(struct Span){index,begin,used,false,begin,records,column,line,p.x,p.y,p.start,p.width};
    } else {
        reused+=goo_count(row);
        replay(cached);
        cached->row=index;
        if (refit) cached->x=p.x;
        cached->column=column;
        cached->line=line;
        // Keep the projected template in sync with the rooted Foil row.
        // Only the edge coordinates change. The immutable byte span stays put.
        if (refit || rebind) {
            Ref prior=__builtin_wasm_table_get(templates,slot), next=value(Array,0);
            for (unsigned i=0;i<goo_count(row);++i) {
                Ref node=copy(prior,i);
                PaintRow item=paint_row(goo_at(row,i));
                if (rebind) {
                    pl_val base=goo_at(paint_get(item,"bindingId"),0);
                    if (base) put(node,literal("bindingId"),join(string_ref(base),string_ref(goo_at(p.suffix,0))));
                }
                if (!refit) { push(next,node); continue; }
                PaintSpan span=paint_placed(item,p.offsets,p.scope.id&1);
                // An item's own clip moves with its leading edge. Resolve
                // from the original row to avoid drift on a reversed resize.
                pl_val own=p.clip ? 0 : paint_get(item,"clip");
                if (own) {
                    PaintRow c=paint_row(own);
                    float x=paint_num(item,"x",0),cx=paint_num(c,"x",0);
                    if (p.scope.id&1) {
                        x=paint_mirror(item,0,x,paint_num(item,"w",0)).x;
                        cx=goo_mirror(0,cx,paint_num(c,"w",0));
                    }
                    float dx=p.x+span.x-x;
                    put(node,literal("clip"),placed_clip(
                        cx+dx,paint_num(c,"y",0)+p.y,
                        paint_num(c,"w",0),paint_num(c,"h",0)));
                }
                put(node,literal("x"),value(Number,p.x+span.x));
                put(node,literal("w"),value(Number,span.w));
                push(next,node);
            }
            __builtin_wasm_table_set(templates,slot,next);
        }
    }
    Ref batch=__builtin_wasm_table_get(templates,slot);
    // A plain group preserves its children's individual clips. Only a
    // shared viewport needs projection onto each returned host object.
    Ref clip=p.clip ? visit(p.clip,Plain,NULL,1) : __builtin_wasm_ref_null_extern();
    if (p.clip && (p.scope.id&1) && !p.width) {
        PaintRow c=paint_row(p.clip);
        put(clip,literal("x"),value(Number,goo_mirror(p.scope.edge,paint_num(c,"x",0),paint_num(c,"w",0))));
    }
    if (p.clip && p.width>0) {
        put(clip,literal("x"),value(Number,p.start));
        put(clip,literal("w"),value(Number,p.width));
    }
    for (unsigned i=0;i<goo_count(row);++i) {
        Ref node=copy(batch,i);
        if (cached->origin!=cached->begin)
            put(node,literal("paintAt"),value(Number,cached->begin+cached->records[i].offset));
        // Translation leaves the immutable template and byte stream alone.
        // A track crops at its own edge even when its contents move farther.
        if (hit && !p.offsets && cached->records && (cached->x!=p.x || cached->start!=p.start)) {
            Record r=cached->records[i];
            float dx=p.x-cached->x;
            put(node,literal("x"),value(Number,r.x+dx));
            if (!p.clip && r.cw>=0)
                put(node,literal("clip"),placed_clip(p.width?p.start:r.cx+dx,r.cy,r.cw,r.ch));
        }
        if (p.clip) put(node,literal("clip"),clip);
        if (hit) put(node,literal("moved"),value(Boolean,1));
        push(out,node);
    }
}

static void mount_row(Ref out, pl_val item, unsigned index, int mode, bool root, pl_val previous, const Placement *style) {
    if (root && previous && item==goo_at(previous,index) &&
        groups<counts[bank] && spans[2*groups+bank].flat && spans[2*groups+bank].row==index) {
        flat_item(out,item,previous,index,style);
        return;
    }
    PaintRow r=paint_row(item);
    pl_val kids=paint_get(r,"children");
    if (!kids) {
        if (root) return flat_item(out,item,previous,index,style);
        push(out,visit(item,Item,style,mode));
        return;
    }
    pl_val columns=goo_at(kids,0), tracks=goo_at(paint_get(r,"tracks"),0);
    Placement p={paint_num(r,"x",0),paint_num(r,"y",0)-paint_num(r,"offset",0),0,0,
                 paint_get(r,"clip"),paint_get(r,"pane"),paint_get(r,"bindingSuffix"),
                 goo_at(paint_get(r,"xOffsets"),0)};
    p.grouped=true;
    if (style) p.scope=style->scope;
    bool mirror=p.scope.id&1;
    if (mirror) p.x=p.scope.edge-p.x;
    if (!tracks) {
        if (root) return retained_group(out,columns,p,index,previous,0,0);
        return children(out,columns,&p,mode);
    }
    unsigned row=paint_num(r,"row",0), count=paint_num(r,"count",1);
    float stride=paint_num(r,"stride",0);
    for (unsigned i=0;i<count;++i,p.y+=stride) {
        for (unsigned j=0;j<goo_count(tracks);++j) {
            PaintRow track=paint_row(goo_at(tracks,j));
            Placement t=p;
            float x=paint_num(track,"x",0), start=paint_num(track,"start",0);
            t.x+=mirror?-x:x;
            t.width=paint_num(track,"width",0);
            t.start=mirror?goo_mirror(p.x,start,t.width):p.x+start;
            pl_val rows=goo_at(goo_at(columns,j),0);
            pl_val cells=goo_at(goo_at(rows,row+i),0);
            if (root && goo_count(cells)) retained_group(out,cells,t,index,previous,j+1,row+i);
            else children(out,cells,&t,mode);
        }
    }
}

static Ref visit(pl_val v, enum Context context, const Placement *at, int mode) {
    unsigned tag=goo_tag(v);
    pl_val arg=goo_at(v,0);
    switch (tag) {
    case Null: case Boolean: return value(tag,arg);
    case String: return string_ref(arg);
    case Number: {
        pl_val n=goo_at(v,1);
        double x=pl_is_nat63(n) ? (double)n : 0;
        if (!pl_is_nat63(n))
            for (size_t i=pl_nat_limb_len(n);i;--i) x=x*0x1p64+pl_nat_limb_at(n,i-1);
        return value(Number,arg?-x:x);
    }
    case Real: return decimal(string_ref(arg));
    case Array: {
        Ref out=value(Array,0);
        bool root=context==RootItems && mode==1 && module.thread->vsp==4;
        PaintRow before=paint_row(root?module.thread->vstack[0]:0);
        pl_val previous=goo_at(paint_get(before,"items"),0);
        PaintScope now=at?at->scope:(PaintScope){0};
        if (root) {
            PaintScope old=paint_scope(paint_get(before,"paintScope"));
            if (old.id!=now.id || old.first!=now.first) trim_groups(bank,0);
        }
        for (unsigned i=0;i<goo_count(arg);++i) {
            pl_val child=goo_at(arg,i);
            if (context==RootItems || context==Items) mount_row(out,child,i,mode,root,previous,
                context==RootItems && now.id && i>=now.first?at:NULL);
            else push(out,visit(child,context==Lines?Line:Plain,at,mode));
        }
        return out;
    }
    case Object: break;
    default: return failed();
    }
    Ref out=value(Object,0);
    Placement placed;
    PaintRow r={0};
    bool mirror=at && (at->scope.id&1);
    if (context==Scene) {
        placed=(Placement){.scope=paint_scope(paint_get(paint_row(v),"paintScope"))};
        at=&placed;
    }
    if (context==Item) {
        r=(PaintRow){arg,goo_keys(arg),0};
        if (at) r.colors=paint_colors(r,at->scope);
        GooPaint p=goo_emit(r);
        float dx=at?at->x:0,dy=at?at->y:0;
        if (at) {
            placed=*at;
            at=&placed;
            if (mirror) {
                float edge=at->grouped?0:at->scope.edge;
                placed.line=paint_mirror(r,edge,p.x,p.w);
                p.x=placed.line.x;
                if (p.cw>=0) p.cx=goo_mirror(edge,p.cx,p.cw);
                p.flags^=Rtl;
                put(out,literal("rtl"),value(Boolean,!!(p.flags&Rtl)));
                put(out,literal("reflectedInput"),value(Boolean,1));
                if (paint_get(r,"lines")) {
                    p.flags=(p.flags&~End)|(placed.line.field?0:End);
                    if (mode!=1) put(out,literal("textEnd"),value(Boolean,!placed.line.field));
                }
                if (placed.line.field) {
                    p.align=placed.line.align;
                    p.flags|=Shaped;
                    put(out,literal("inputAlignment"),p.align==1?literal("center"):p.align?literal("right"):literal(""));
                    if (mode!=1) put(out,literal("shapeText"),value(Boolean,1));
                }
            }
            if (at->offsets) {
                PaintSpan span=paint_placed(r,at->offsets,mirror);
                dx+=span.x-p.x;
                float label=goo_label_shift(dx,span.w-p.w,p.flags&End);
                placed.x=label;
                p.w=span.w;
                put(out,literal("w"),value(Number,p.w));
            }
            p.x+=dx; p.y+=dy;
            put(out,literal("x"),value(Number,p.x));
            put(out,literal("y"),value(Number,p.y));
            if (at->pane) put(out,literal("pane"),string_ref(goo_at(at->pane,0)));
            if (at->clip) {
                PaintRow c=paint_row(at->clip);
                p.cx=paint_num(c,"x",0); p.cy=paint_num(c,"y",0);
                p.cw=paint_num(c,"w",0); p.ch=paint_num(c,"h",0);
                if (mirror) p.cx=goo_mirror(at->scope.edge,p.cx,p.cw);
            } else { p.cx+=dx; p.cy+=dy; }
            if (at->width>0) {p.cx=at->start; p.cw=at->width;}
            if (p.cw>=0) put(out,literal("clip"),placed_clip(p.cx,p.cy,p.cw,p.ch));
        }
        if (at && at->record)
            *at->record=(Record){at->record->offset,p.x,p.cx,p.cy,p.cw,p.ch};
        put(out,literal("paintAt"),value(Number,paint_record(r,p,at?at->x:dx,dy,mirror?&placed.line:NULL)));
    }
    for (unsigned i=0;i<goo_count(arg);++i) {
        pl_val pair=goo_at(arg,i),key=goo_at(pair,0),child=goo_at(pair,1);
        enum Context next=Plain;
        if (context==Scene && (named(key,"paintScope") || named(key,"paintAlternate"))) continue;
        if (context==Scene && named(key,"items")) next=RootItems;
        if (context==Templates) {
            if (named(key,"empty")) next=Item;
            if (named(key,"next")||named(key,"previous")) next=Items;
        }
        if (context==Item) {
            if (mode==1 && paint_only(key)) continue;
            if (mirror && (named(key,"rtl") || named(key,"reflectedInput") || named(key,"textEnd") ||
                (at->line.field && (named(key,"inputAlignment") || named(key,"shapeText"))))) continue;
            if (r.colors && goo_tag(child)==String) {
                char name[16];
                size_t length=pl_nat_byte_len(key);
                if (length<sizeof name) {
                    goo_text(key,name); name[length]=0;
                    child=goo_color(r,name,child);
                }
            }
            if (at && at->offsets && (named(key,"w") || named(key,"fromX") || named(key,"toX"))) continue;
            if (at && (named(key,"x")||named(key,"y")||named(key,"clip")||
                       (at->pane && named(key,"pane")))) continue;
            if (named(key,"retainedFilter")) next=Templates;
            if (named(key,"lines")) next=Lines;
            if (at && at->suffix && named(key,"bindingId")) {
                put(out,string_ref(key),join(string_ref(goo_at(child,0)),string_ref(goo_at(at->suffix,0))));
                continue;
            }
        }
        if (at && context==Line && (named(key,"x") || named(key,"baseline"))) {
            bool x=named(key,"x");
            float pos=paint_num((PaintRow){arg,UINT64_MAX,0},x?"x":"baseline",0);
            if (mirror && x) pos=paint_line_x(at->line,pos);
            put(out,string_ref(key),value(Number,pos+(x?at->x:at->y)));
        } else put(out,string_ref(key),visit(child,next,next==RootItems || next==Lines?at:NULL,mode));
    }
    return out;
}

static Ref scene_value(pl_val reply,int mode) {
    if (!mode) return visit(reply,Plain,NULL,0);
    if (module.thread->vsp==4) select_groups(reply);
    begin_stream();
    groups=reused=retained=0;
    Ref result=visit(reply,Scene,NULL,mode);
    trim_groups(bank,groups);
    return result;
}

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

// Group coordinates are local. A table band adds a shared track layout
// to this same transform. Never mutate the retained children to place them.
typedef struct {
    float x, y, start, width;
    pl_val clip, pane, suffix;
} Placement;
enum Context { Plain, Scene, Items, Item, Templates, Lines, Line };
static Ref visit(pl_val v, enum Context context, const Placement *at, int mode);
static void children(Ref out, pl_val row, const Placement *at, int mode) {
    for (unsigned i=0; i<goo_count(row); ++i)
        push(out,visit(goo_at(row,i),Item,at,mode));
}

// A retained group owns a byte range and a private array of host values.
// The previous PLAN row stays on Enki's traced stack. No raw PLAN address
// enters the cache. A miss overwrites the slot and dropping a group releases it.
static Ref templates[0];
static struct Span { unsigned row, begin, end; } *spans;
static unsigned held, groups, reused;
__attribute__((export_name("pin_reused"))) unsigned pin_reused(void) { return reused; }
static void clear_groups(unsigned keep) {
    for (unsigned i=keep; i<held; ++i)
        __builtin_wasm_table_set(templates,i,__builtin_wasm_ref_null_extern());
    held=keep;
    if (!keep) {free(spans);spans=NULL;}
}
static void clipped_group(Ref out, pl_val row, Placement p, unsigned index) {
    unsigned slot=groups++;
    if (slot>=__builtin_wasm_table_size(templates))
        __builtin_wasm_table_grow(templates,__builtin_wasm_ref_null_extern(),16);
    if (!spans || slot>=held)
        spans=realloc(spans,__builtin_wasm_table_size(templates)*sizeof(*spans));
    bool hit=false;
    if (slot<held && spans[slot].begin==used) {
        PaintRow previous=paint_row(module.thread->vstack[0]);
        pl_val old=goo_at(paint_get(previous,"items"),0);
        PaintRow before=paint_row(goo_at(old,spans[slot].row));
        hit=row==goo_at(paint_get(before,"children"),0) &&
            p.x==paint_num(before,"x",0) &&
            p.y==paint_num(before,"y",0)-paint_num(before,"offset",0) &&
            goo_at(p.pane,0)==goo_at(paint_get(before,"pane"),0);
    }
    if (!hit) {
        unsigned begin=used;
        Ref batch=value(Array,0);
        children(batch,row,&p,1);
        __builtin_wasm_table_set(templates,slot,batch);
        spans[slot]=(struct Span){index,begin,used};
    } else {
        reused+=goo_count(row);
        used=spans[slot].end;
        spans[slot].row=index;
    }
    Ref batch=__builtin_wasm_table_get(templates,slot);
    Ref clip=visit(p.clip,Plain,NULL,1);
    for (unsigned i=0;i<goo_count(row);++i) {
        Ref node=copy(batch,i);
        put(node,literal("clip"),clip);
        if (hit) put(node,literal("moved"),value(Boolean,1));
        push(out,node);
    }
}

static void mount_row(Ref out, pl_val item, unsigned index, int mode) {
    PaintRow r=paint_row(item);
    pl_val kids=paint_get(r,"children");
    if (!kids) {
        push(out,visit(item,Item,NULL,mode));
        return;
    }
    pl_val columns=goo_at(kids,0), tracks=goo_at(paint_get(r,"tracks"),0);
    Placement p={paint_num(r,"x",0),paint_num(r,"y",0)-paint_num(r,"offset",0),0,0,
                 paint_get(r,"clip"),paint_get(r,"pane"),paint_get(r,"bindingSuffix")};
    if (!tracks) {
        if (mode==1 && module.thread->vsp==3 && p.clip && !p.suffix)
            return clipped_group(out,columns,p,index);
        return children(out,columns,&p,mode);
    }
    unsigned row=paint_num(r,"row",0), count=paint_num(r,"count",1);
    float stride=paint_num(r,"stride",0);
    for (unsigned i=0;i<count;++i,p.y+=stride) {
        for (unsigned j=0;j<goo_count(tracks);++j) {
            PaintRow track=paint_row(goo_at(tracks,j));
            Placement t=p;
            t.x+=paint_num(track,"x",0);
            t.start+=p.x+paint_num(track,"start",0);
            t.width=paint_num(track,"width",0);
            pl_val rows=goo_at(goo_at(columns,j),0);
            children(out,goo_at(goo_at(rows,row+i),0),&t,mode);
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
        for (unsigned i=0;i<goo_count(arg);++i) {
            pl_val child=goo_at(arg,i);
            if (context==Items) mount_row(out,child,i,mode);
            else push(out,visit(child,context==Lines?Line:Plain,at,mode));
        }
        return out;
    }
    case Object: break;
    default: return failed();
    }
    Ref out=value(Object,0);
    if (context==Item) {
        PaintRow r={arg,goo_keys(arg)};
        GooPaint p=goo_emit(r);
        float dx=at?at->x:0,dy=at?at->y:0;
        if (at) {
            p.x+=dx; p.y+=dy;
            put(out,literal("x"),value(Number,p.x));
            put(out,literal("y"),value(Number,p.y));
            if (at->pane) put(out,literal("pane"),string_ref(goo_at(at->pane,0)));
            if (at->clip) {
                PaintRow c=paint_row(at->clip);
                p.cx=paint_num(c,"x",0); p.cy=paint_num(c,"y",0);
                p.cw=paint_num(c,"w",0); p.ch=paint_num(c,"h",0);
            } else { p.cx+=dx; p.cy+=dy; }
            if (at->width>0) {p.cx=at->start; p.cw=at->width;}
            if (p.cw>=0) {
                Ref clip=value(Object,0);
                put(clip,literal("x"),value(Number,p.cx)); put(clip,literal("y"),value(Number,p.cy));
                put(clip,literal("w"),value(Number,p.cw)); put(clip,literal("h"),value(Number,p.ch));
                put(out,literal("clip"),clip);
            }
        }
        put(out,literal("paintAt"),value(Number,paint_record(r,p,dx,dy)));
    }
    for (unsigned i=0;i<goo_count(arg);++i) {
        pl_val pair=goo_at(arg,i),key=goo_at(pair,0),child=goo_at(pair,1);
        enum Context next=Plain;
        if (context==Scene && named(key,"items")) next=Items;
        if (context==Templates) {
            if (named(key,"empty")) next=Item;
            if (named(key,"next")||named(key,"previous")) next=Items;
        }
        if (context==Item) {
            if (mode==1 && paint_only(key)) continue;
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
            put(out,string_ref(key),value(Number,paint_num((PaintRow){arg,UINT64_MAX},x?"x":"baseline",0)+(x?at->x:at->y)));
        } else put(out,string_ref(key),visit(child,next,at,mode));
    }
    return out;
}

static Ref scene_value(pl_val reply,int mode) {
    if (!mode) return visit(reply,Plain,NULL,0);
    used=groups=reused=0;
    Ref result=visit(reply,Scene,NULL,mode);
    clear_groups(groups);
    return result;
}

// The host borrows only normalized terms. No allocation on the PLAN heap,
// callbacks into the evaluator, or retained heap addresses inside a command.
#pragma once
#include <stdint.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
typedef struct { uint64_t row, keys, colors; } PaintRow;
// The native decoder keeps some fields in its existing typed Item. Let
// the compiler discard reads of members that target does not consume.
static inline __attribute__((pure)) PaintRow paint_row(uint64_t obj) {
    uint64_t fields=obj?goo_at(obj,0):0;
    PaintRow r={fields,fields?goo_keys(fields):0,0};
    return r;
}
static inline __attribute__((pure)) uint64_t paint_get(PaintRow r,const char* name) {
    return r.row?goo_lookup(r.row,name,r.keys):0;
}
static inline __attribute__((pure)) int paint_bool(uint64_t v,int def) { return v?goo_at(v,0)!=0:def; }
static inline __attribute__((pure)) int paint_is(uint64_t v,const char* name) {
    if(!v) return 0;
    uint64_t atom=goo_at(v,0);
    size_t n=strlen(name);
    // Short PLAN cords are little-endian immediates. All rule names are
    // compile-time literals, so this folds to a single integer comparison.
    if(n<8) {
        uint64_t value=0;
        for(size_t i=0;i<n;++i) value|=(uint64_t)(unsigned char)name[i]<<(8*i);
        return atom==value;
    }
    char text[48];
    if(n>sizeof text || goo_text(atom,NULL)!=n) return 0;
    goo_text(atom,text);
    return !memcmp(text,name,n);
}
static inline __attribute__((pure)) float paint_num(PaintRow r,const char* key,float def) {
    uint64_t v=paint_get(r,key);
    if(!v) return def;
    uint64_t a=goo_at(v,0);
    if(goo_count(v)==2) {
        uint64_t magnitude=goo_at(v,1);
        if(magnitude>9007199254740991ULL || a>1) return NAN;
        float n=(float)magnitude;
        return a?-n:n;
    }
    char text[64];
    size_t n=goo_text(a,NULL);
    if(!n || n>=sizeof text) return NAN;
    goo_text(a,text);
    text[n]=0;
    char *end;
    float value=strtof(text,&end);
    return end==text+n?value:NAN;
}
static inline uint64_t paint_alias(PaintRow r,uint64_t v,unsigned family,const char *token) {
    if (goo_tag(v)!=String) return v;
    uint64_t name=goo_at(paint_get(r,token),0);
    uint64_t key=name?name:goo_at(v,0);
    char text[96];
    size_t n=goo_text(key,NULL);
    if (!n || n>=sizeof text || (!name && n!=7)) return v;
    goo_text(key,text);
    text[n]=0;
    uint64_t aliases=goo_at(goo_at(r.colors,name?3:family),0);
    uint64_t color=goo_lookup(aliases,text,UINT64_MAX);
    return color?color:v;
}
static inline __attribute__((pure)) int paint_rgb(uint64_t v,int def) {
    if(!v) return def;
    if(goo_count(v)==2) return (int)goo_at(v,1);
    uint64_t atom=goo_at(v,0);
    char text[8];
    if(goo_text(atom,NULL)!=7) return paint_is(v,"none") || paint_is(v,"transparent") ? -1 : -2;
    goo_text(atom,text);
    text[7]=0;
    if(text[0]!='#' || strspn(text+1,"0123456789abcdefABCDEF")!=6) return -2;
    return (int)strtol(text+1,NULL,16);
}
// Resolve both edges from the original child, never from a previously
// rounded frame. Foil owns the displacement table and its rounding rules.
typedef struct { float x, w; } PaintSpan;
static inline float paint_shift(uint64_t offsets,uint64_t key) {
    uint64_t index=goo_at(key,1);
    if (index>=goo_count(offsets)) return 0;
    uint64_t v=goo_at(offsets,(unsigned)index), magnitude=goo_at(v,1);
    if (magnitude>1000000) return 0;
    return goo_at(v,0)?-(float)magnitude:(float)magnitude;
}
#define GOO_EMIT 1
#include "display-plan.h"
#undef GOO_EMIT

// Borrow a Foil scope during one decode. Only the numeric identity and
// geometry may be used for invalidation across calls into Enki.
typedef struct { unsigned first; uint64_t id; float edge; uint64_t colors; } PaintScope;
static inline PaintScope paint_scope(uint64_t value) {
    PaintRow r=paint_row(value);
    PaintScope s={(unsigned)paint_num(r,"first",0),goo_at(paint_get(r,"id"),1),
                  paint_num(r,"edge",0),goo_at(paint_get(r,"colors"),0)};
    return s;
}
static inline uint64_t paint_colors(PaintRow r,PaintScope s) {
    return s.colors && !paint_bool(paint_get(r,"isolatedTheme"),0)?s.colors:0;
}
typedef struct { float x,origin; int field,align; } PaintMirror;
static inline PaintMirror paint_mirror(PaintRow r,float edge,float x,float w) {
    uint64_t kind=paint_get(r,"kind");
    int field=goo_field(kind);
    // A viewport scrim keeps its origin when only the content is mirrored.
    float left=paint_bool(paint_get(r,"viewportFixed"),0)?x:goo_mirror(edge,x,w);
    if (paint_is(kind,"image")) {
        PaintRow clip=paint_row(paint_get(r,"clip"));
        float a=paint_num(clip,"x",0), width=paint_num(clip,"w",0);
        if (clip.row && w>width && x<=a) left=goo_relative(edge,a,width,x);
    }
    uint64_t align=field?paint_get(r,"inputAlignment"):0;
    PaintMirror m={left,field?goo_relative(edge,x,w,0):edge,field,
                   paint_is(align,"center")?1:paint_is(align,"right")?0:2};
    return m;
}
static inline float paint_line_x(PaintMirror m,float x) {
    return m.field ? m.origin+x : m.origin-x;
}
static inline PaintSpan paint_placed(PaintRow r,uint64_t offsets,int mirror) {
    float x=paint_num(r,"x",0), w=paint_num(r,"w",0);
    float a=paint_shift(offsets,paint_get(r,"fromX"));
    float b=paint_shift(offsets,paint_get(r,"toX"));
    // Reflect sprites about their visible clip before applying the far anchor.
    PaintSpan span={mirror?paint_mirror(r,0,x,w).x-b:x+a, fmaxf(0,w+b-a)};
    return span;
}

// One stream per gallery reactor. The JS host takes an owned copy before
// returning to the evaluator. Every record and inline label is word-aligned.
#include "paint-source.h"
static uint8_t *commands, *previous_commands;
static size_t used, capacity, previous_capacity;
// A changed command may grow over the next retained record before it is
// visited. Read only the previous stream while writing the current one.
static void begin_stream(void) {
    uint8_t *data=commands;
    size_t bytes=capacity;
    commands=previous_commands; capacity=previous_capacity; used=0;
    previous_commands=data; previous_capacity=bytes;
}
__attribute__((export_name("pin_bytes"))) size_t pin_bytes(void) {return used;}
__attribute__((export_name("pin_list"))) const uint8_t *pin_list(void) {return commands;}

static void *append_bytes(size_t n) {
    size_t end=used+((n+3)&~(size_t)3);
    if(end>capacity) {
        capacity=end+end/2+4096;
        commands=realloc(commands,capacity);
    }
    void *p=commands+used;
    used=end;
    return p;
}
// Send Foil's defaults once. Each command can be read independently,
// including a template referenced more than once in a projected viewport.
enum { paint_words = sizeof(GooPaint)/4 };
_Static_assert(sizeof(GooPaint)%4==0 && paint_words<64, "display mask");
static size_t append_record(const GooPaint *p) {
    static uint32_t defaults[paint_words];
    if(!used) {
        GooPaint base=goo_emit((PaintRow){0});
        memcpy(defaults,&base,sizeof base);
        memcpy(append_bytes(sizeof base),defaults,sizeof base);
    }
    uint32_t words[paint_words], body[paint_words];
    memcpy(words,p,sizeof words);
    uint64_t mask=0;
    unsigned n=0;
    for(unsigned i=0;i<paint_words;i++) if(words[i]!=defaults[i]) {
        mask|=UINT64_C(1)<<i;
        body[n++]=words[i];
    }
    size_t offset=used;
    uint8_t *out=append_bytes(8+4*n);
    memcpy(out,&mask,8);
    memcpy(out+8,body,4*n);
    return offset;
}
static size_t paint_record(PaintRow r,GooPaint p,float dx,float dy,const PaintMirror *mirror) {
    uint64_t lines=goo_at(paint_get(r,"lines"),0);
    int field=(p.flags&Editable)!=0;
    p.lines=field?1:goo_count(lines);
    size_t offset=append_record(&p);
    for(unsigned i=0;i<p.lines;++i) {
        PaintRow line=paint_row(goo_at(lines,i));
        uint64_t atom=goo_at(field?paint_get(r,"placeholder"):paint_get(line,"text"),0);
        float x=paint_num(line,"x",NAN);
        GooLabel l={(mirror?paint_line_x(*mirror,x):x)+dx,paint_num(line,"baseline",NAN)+dy,paint_num(line,"width",-1),goo_text(atom,NULL)};
        memcpy(append_bytes(sizeof l),&l,sizeof l);
        if(l.bytes) {
            char *dst=append_bytes(l.bytes);
            goo_text(atom,dst);
            memset(dst+l.bytes,0,(-l.bytes)&3);
        }
    }
    return offset;
}

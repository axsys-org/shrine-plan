// Browser adapter for the native FreeType cache and shared shaped-line engine.
// Text input uses UTF-16 positions. Only complex runs need the UTF-8 mapping.
#include <algorithm>
#include <vector>
#include <stdint.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include <hb-ft.h>
#include <fribidi.h>
#include <utf8proc.h>
#include "text.h"
#include "input_mask.hpp"
#include "raster.h"
#include "display.h"

using namespace goo_text;
using Unit = unsigned short;
using Bytes = unsigned char*;
using Color = goo_display::Tint;
using Quad = goo_display::Tile;
struct Field;
using Stop = goo_text::Caret;
#include "text-api.h"
#include "paths.h"

static FT_Library library;
static Bytes file;
static int length;
struct SceneFonts {
    FT_Face faces[foil_input::faceCount]{};
    FT_Face fallback_face(int i) { return faces[foil_input::primaryCount+i]; }
    FT_UInt resolve_glyph(FT_Face& face,unsigned cp) { return goo_text::resolve(*this,face,cp); }
};
static SceneFonts fonts;
Bytes fontData(int size) {
    length=size;
    file=(Bytes)malloc(size);
    return file;
}
int loadFace(int slot,int size) {
    if(!file || length!=size || slot<0 || slot>=foil_input::faceCount || fonts.faces[slot]) return 0;
    if(!library && FT_Init_FreeType(&library)) return 0;
    // FreeType borrows the immutable bytes for the lifetime of this WASM instance.
    if(FT_New_Memory_Face(library,file,size,0,&fonts.faces[slot])) {free(file);file=nullptr;return 0;}
    file=nullptr;
    return 1;
}
#include "scene_bidi.hpp"
static ShapedLines lines;
int shapes() {return lines.shape_count;}

static constexpr int pageSize=1024, maxPages=32;
static Cache cache;
static Run run;
static Unit* source;
static int reserved;
static Quad *quads, *lastBatch;
static int capacity,count;
static Color paint[2];
static float scaleX,scaleY;

Unit* reserve(int n) {
    if(n+1>reserved) {
        reserved=n+64;
        source=(Unit*)realloc(source,reserved*sizeof(Unit));
    }
    return source;
}
// The input and pattern share the UTF-16 staging buffer. A negative result
// rejects the edit. The first two units return the mapped caret on success.
int formatEdit(int length,int cursor,int pattern,int fraction,int cells) {
    if(length<0 || length>65536 || pattern<0 || pattern>128 || length+pattern>reserved) return -1;
    struct Units {
        const Unit* data;
        size_t remaining;
        unsigned read() { --remaining; return *data++; }
    };
    std::string mask;
    for(int i=0;i<pattern;++i) {
        const Unit c=source[length+i];
        if(c<32 || c>126) return -1;
        mask.push_back(char(c));
    }
    std::string text;
    size_t at;
    if(!format_edit(Units{source,size_t(length)},cursor,mask,fraction,cells,text,at)) return -1;
    reserve(int(text.size())+2);
    source[0]=Unit(at);
    source[1]=Unit(at>>16);
    for(size_t i=0;i<text.size();++i) source[i+2]=Unit(text[i]);
    return int(text.size());
}
Color* colors() { return paint; }
Quad* batch() {return lastBatch;}
static unsigned generation;
void reset() { cache.clear(); ++generation; }
int cached() { return cache.size(); }
void viewport(float x,float y) { scaleX=x; scaleY=y; }

static Quad& quad(float x,float y,float w,float h,Color ink) {
    if(count==capacity) {
        capacity=capacity?capacity*2:128;
        quads=(Quad*)realloc(quads,sizeof(Quad)*capacity);
    }
    Quad& out=quads[count++];
    lastBatch=quads;
    out={x,y,x+w,y+h,0,0,0,0,ink,{},0,0,0,0};
    return out;
}

static unsigned scalar(const Unit* s,int& at,int n) {
    unsigned c=s[at++];
    if(c>=0xd800 && c<0xdc00 && at<n && (s[at]&0xfc00)==0xdc00)
        c=0x10000+((c-0xd800)<<10)+(s[at++]-0xdc00);
    return c;
}

static std::vector<unsigned char> patch;
static const Glyph* lookup(FT_Face face,int pixels,unsigned id,bool raster) {
    const Cache::Key key{size_t(face),float(pixels),id};
    Glyph* g=cache.find(key);
    if(g && (g->ready || !raster)) return g;
    if(!goo_text::load(face,pixels,id)) return nullptr;
    FT_GlyphSlot slot=face->glyph;
    if(!g) {
        Glyph fresh{};
        fresh.advance=float(slot->linearHoriAdvance)/65536.f;
        g=cache.insert(key,fresh);
    }
    if(raster) {
        if(!goo_text::render(slot,*g)) return nullptr;
        if(g->w && g->h) {
            if(!cache.place(*g,pageSize,maxPages)) {g->ready=false;return nullptr;}
            int w=g->w+2,h=g->h+2;
            patch.resize(w*h);
            goo_text::mask(slot->bitmap,patch.data());
            upload(patch.data(),g->x-1,g->y-1,g->page,w,h);
        }
    }
    return g;
}

struct Font {
    FT_Face face;
    int pixels;
    float scale,spacing;
    bool masked,rtl,shape;
    bool complex(const Unit* s,int n) const {
        if(masked) return false;
        if(shape || rtl) return true;
        for(int i=0;i<n;i++) if(s[i]>=0x300) return true;
        return false;
    }
    const Glyph* get(unsigned cp,bool raster) const {
        FT_Face f=face;
        unsigned id=fonts.resolve_glyph(f,masked?0x2022:cp=='\t'?' ':cp);
        return lookup(f,pixels,id,raster);
    }
};

// Map only source boundaries, preserving surrogate pairs and joined clusters.
struct Encoded {
    std::vector<char> bytes;
    std::vector<int> units;
    const ShapedLine& shape(Font f,const Unit* s,int n) {
        bytes.resize(3*n+1);
        units.resize(3*n+1);
        int at=0;
        for(int i=0;i<n;) {
            units[at]=i;
            unsigned cp=scalar(s,i,n);
            if(cp>=0xd800 && cp<=0xdfff) cp=0xfffd;
            at+=utf8proc_encode_char(cp,(uint8_t*)bytes.data()+at);
        }
        units[at]=n;
        bytes[at]=0;
        return lines.get(fonts,f.face,bytes.data(),at,f.pixels,f.rtl,false);
    }
};
static Encoded encoded;

struct Field : Rows {
    std::vector<Unit> value;
    Font font{};
    float x=0,top=0,pitch=0;
    bool multi=false, upstream=false;
    std::vector<float> advances;
    bool layout(int n,Font f,float span,bool fixed,bool many) {
        if(count && length==n && width==span && no_wrap==fixed && multi==many &&
           font.face==f.face && font.pixels==f.pixels && font.spacing==f.spacing && font.scale==f.scale &&
           font.masked==f.masked && font.rtl==f.rtl && font.shape==f.shape &&
           (!n || !memcmp(value.data(),source,n*sizeof(Unit)))) return false;
        value.assign(source,source+n);
        font=f; multi=many;
        begin(n,span,fixed);
        for(int i=0;i<n;) {
            int start=i,stop=i;
            while(stop<n && source[stop]!='\n') ++stop;
            if(f.complex(source+i,stop-i) && stop>i) {
                const ShapedLine& shaped=encoded.shape(f,source+i,stop-i);
                advances.assign(stop-i,-1);
                for(const auto& seg:shaped.segments)
                    advances[encoded.units[seg.first]]=(seg.right-seg.left)*f.scale;
                while(i<stop) {
                    int at=i++;
                    while(i<stop && advances[i-start]<0) ++i;
                    push(at,i,source[at],fmaxf(0,advances[at-start]),true,true,false);
                }
            } else while(i<stop) {
                int at=i;
                unsigned c=scalar(source,i,stop);
                const Glyph* g=f.get(c,false);
                float a=((g?g->advance:0)*f.scale+f.spacing)*(c=='\t' && !f.masked?4:1);
                push(at,i,c,a,true,true,false);
            }
            if(i<n) {push(i,i+1,'\n',0,true,true,false);++i;}
        }
        first=int(foil_input::scroll(first,0,count-1));
        return true;
    }
    void ensure(int row) {
        if(visual(row)) return;
        int at=rows[row],n=end(row)-at;
        if(!n || !font.complex(value.data()+at,n)) return;
        const ShapedLine& line=encoded.shape(font,value.data()+at,n);
        for(const auto& [byte,pos]:line.stops) record(row,at+encoded.units[byte],pos*font.scale);
    }
};
Field* field() { return new(malloc(sizeof(Field))) Field{}; }
void drop(Field* f) { f->~Field(); free(f); }
int scroll(Field* f,int lines) {
    if(!f->multi) return 0;
    int before=f->first;
    f->scroll(lines);
    return before!=f->first;
}

static Stop result;
Stop* hit(Field* f,float x,float y,float top,float bottom) {
    if(!f->count) return nullptr;
    result=hit_caret(*f,x-f->x,y,f->top,f->pitch,top,bottom);
    return &result;
}
Stop* move(Field* f,int n,int caret,int upstream,int key,float column) {
    if(!f->multi || key<foil_input::Up || key>foil_input::End || caret<0 || caret>n) return nullptr;
    f->layout(n,f->font,f->width,f->no_wrap,true);
    result=move_caret(*f,caret,upstream,key,column);
    return &result;
}

struct Line {
    Font font;
    float size,radius;
    unsigned mode;
    bool slug;
    bool glyph(FT_Face face,unsigned id,float x,float base,float ratio,const Glyph* cached=nullptr) const {
        if(slug && (mode==1 || mode==13)) {
            if(const OutlineGlyph* outline=outlines.get(store,face,id)) {
                float4 b=outline->bounds;
                if(b.x>=b.z || b.y>=b.w) return true;
                float padX=1/scaleX,padY=1/scaleY,em=size*ratio;
                if(em<=0 || size<=0) return true;
                Quad& q=quad(x+b.x*em-padX,base-b.w*size-padY,(b.z-b.x)*em+2*padX,(b.w-b.y)*size+2*padY,paint[0]);
                q.u0=b.x-padX/em; q.v0=b.w+padY/size;
                q.u1=b.z+padX/em; q.v1=b.y-padY/size;
                float sx=pathBands/(b.z-b.x),sy=pathBands/(b.w-b.y);
                q.stroke={sx,sy,-b.x*sx,-b.y*sy};
                q.radius=size; q.border=em; q.page=outline->first; q.kind=11;
                if(mode==13) {
                    q.kind=14; q.radius=paint[1].r; q.border=paint[1].g;
                    q.page|=unsigned(paint[1].b)<<20;
                }
                return true;
            }
        }
        const Glyph* mask=cached && cached->ready?cached:lookup(face,font.pixels,id,true);
        if(!mask) return false;
        const Glyph& g=*mask;
        if(g.w && g.h) {
            float sx=font.scale*ratio*scaleX, sy=font.scale*scaleY;
            float l=roundf(x*scaleX+(g.left-1)*sx)/scaleX;
            float t=roundf(base*scaleY-(g.top+1)*sy)/scaleY;
            Quad& q=quad(l,t,(g.w+2)*sx/scaleX,(g.h+2)*sy/scaleY,paint[0]);
            q.u0=(g.x-1)/float(pageSize); q.v0=(g.y-1)/float(pageSize);
            q.u1=(g.x+g.w+1)/float(pageSize); q.v1=(g.y+g.h+1)/float(pageSize);
            q.stroke=paint[1]; q.radius=radius; q.kind=mode; q.page=g.page;
        }
        return true;
    }
    bool draw(const Unit* text,int n,float x,float base,float width,float left,float box,int align,bool end,
              Field* f,int row,int caret,int anchor,bool upstream) const {
        const ShapedLine* shaped=font.complex(text,n)?&encoded.shape(font,text,n):nullptr;
        run.begin(shaped?0:n);
        if(shaped) run.measured=shaped->width*font.scale;
        else for(int i=0;i<n;) {
            int at=i;
            unsigned cp=scalar(text,i,n);
            const Glyph* g=font.get(cp,!slug || (mode!=1 && mode!=13));
            if(!g) return false;
            run.add(at,g,font.scale,i==n?0:font.spacing);
            if(cp=='\t' && !font.masked) {
                float extra=3*g->advance*font.scale+4*font.spacing-(i==n?0:font.spacing);
                run.data[run.count-1].advance+=extra; run.measured+=extra;
            }
        }
        float ratio=run.fit(width);
        x=run.origin(x,ratio,left,box,end,align);
        if(f) {
            if(shaped && !f->visual(row))
                for(const auto& [byte,pos]:shaped->stops) f->record(row,f->rows[row]+encoded.units[byte],pos*font.scale);
            if(!f->multi && caret>=0) x-=fmaxf(0,x+f->column(row,caret)-left-box+5);
            f->x=x;
            if(caret>=0 && anchor!=caret) {
                int start=f->rows[row], stop=f->end(row);
                int lo=caret<anchor?caret:anchor, hi=caret<anchor?anchor:caret;
                lo=lo<start?start:lo; hi=hi>stop?stop:hi;
                const Color highlight=mode==13?Color{38/255.f,62/255.f,165/255.f,1}:Color{197/255.f,217/255.f,236/255.f,1};
                if(hi>lo && shaped) {
                    for(const auto& seg:shaped->segments)
                        if(start+encoded.units[seg.first]>=lo && start+encoded.units[seg.last]<=hi)
                            quad(x+seg.left*font.scale,base-size,(seg.right-seg.left)*font.scale,size*1.18f,highlight);
                } else if(hi>lo) quad(x+f->pos_x(row,lo),base-size,f->prefix[hi]-f->prefix[lo],size*1.18f,highlight);
            }
        }
        float origin=x;
        if(shaped) {
            for(const auto& pos:shaped->glyphs)
                if(!glyph(pos.face,pos.id,x+pos.x*font.scale*ratio,base+pos.y*font.scale,ratio)) return false;
        } else for(const Placed& p:run) {
            FT_Face face=font.face;
            unsigned id=0;
            if(slug && (mode==1 || mode==13)) {
                int i=int(p.byte);
                unsigned cp=scalar(text,i,n);
                id=fonts.resolve_glyph(face,font.masked?0x2022:cp=='\t'?' ':cp);
            }
            if(!glyph(face,id,x,base,ratio,p.glyph)) return false;
            x+=p.advance*ratio;
        }
        if(f && caret>=0 && f->row_for(caret,upstream)==row)
            quad(origin+f->column(row,caret),base-size,1,size*1.15f,mode==13?Color{.91f,.93f,1,1}:paint[0]);
        return true;
    }
};
int draw(Field* f,int n,int face,float size,float density,float spacing,float x,float base,float width,
                   float left,float box,float height,int align,int flags,int caret,int anchor,unsigned mode,float radius,int number) {
    count=0;
    if(face<0 || face>=foil_input::faceCount || !fonts.faces[face]) face=0;
    int pixels=int(fminf(448,fmaxf(1,roundf((flags&Material)?foil_input::mask(size*density):size*density))));
    Font font{fonts.faces[face],pixels,size/pixels,spacing,bool(flags&Masked),bool(flags&Rtl),bool(flags&Shaped)};
    Line line{font,size,radius,mode,bool(flags&Slug)};
    if(!f) return line.draw(source,n,x,base,width,left,box,align,flags&End,nullptr,0,-1,0,false)?count:-1;
    if(caret>n) caret=n;
    if(anchor>n) anchor=n;
    bool multi=flags&Multi, editor=flags&Editor, upstream=flags&Upstream;
    float span=multi?fmaxf(1,box-(x-left)-8):box;
    bool changed=f->layout(n,font,span,!multi || (flags&Fixed),multi);
    f->pitch=fmaxf(1,size*(editor?1.6f:1.35f));
    f->top=base-size;
    f->visible=multi?int(fmaxf(1,floorf(height/f->pitch))):1;
    if(caret>=0 && (changed || f->last_caret!=caret || upstream!=f->upstream)) f->reveal(f->row_for(caret,upstream));
    f->last_caret=caret;
    f->upstream=upstream;
    f->scroll(0);
    for(int r=f->first;r<f->count && r<f->first+f->visible+(multi?1:0);++r) {
        int at=f->rows[r];
        float y=base+(r-f->first)*f->pitch;
        if(editor && (!r || f->logical[r-1]!=f->logical[r])) {
            Unit digits[12]; int len=0;
            for(int v=f->logical[r]+1+number;v;v/=10) digits[11-len++]=Unit('0'+v%10);
            Color ink=paint[0]; paint[0]={.45f,.45f,.45f,1};
            if(!line.draw(digits+12-len,len,left+9,y,-1,0,0,0,false,nullptr,0,-1,0,false)) return -1;
            paint[0]=ink;
        }
        if(!line.draw(source+at,f->end(r)-at,x,y,-1,left,box,align,false,f,r,caret,anchor,upstream)) return -1;
    }
    return count;
}

#include "display-list.h"

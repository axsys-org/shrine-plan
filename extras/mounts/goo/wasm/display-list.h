// Each renderer owns a WASM instance. No pointer into a JS typed array survives
// an export. Source indices refer to the current immutable Foil projection.
#include "display-plan.h"
#include "icon-path.h"
namespace browser_list {
using namespace goo_display;
struct Label { int offset,length; float x,baseline,width; };
struct Detail {
    Effect effect;
    unsigned flags;
    int focusFor,ink,hoverInk,hoverFill,maximum,value;
    Field* field;
    int face,align,row;
    float size,spacing,left,baseline;
    int first,labels;
    unsigned path;
    int image,material,curve,spin,shimmer,highlight,mode;
    float turns,half,period,angle,scale,pitch,zoom,film;
    double epoch;
    int cachedFirst,cachedCount,cachedInk;
};
struct Pass {
    Box clip;
    float first,count,resource;
    float root[12];
};
static_assert(sizeof(Pass)==19*sizeof(float));
struct Mark { int before; Box bounds; int color; };
static List list;
static std::vector<Detail> details;
static std::vector<Label> labels;
static std::vector<Unit> text;
static std::vector<Unit> drafts;
static std::vector<Label> values;
static std::vector<Pass> draws;
static std::vector<Mark> marks;
static std::vector<Quad> output,retained;
static bool moving;
// First band plus one. Texture indices survive vector growth and font-cache resets.
static unsigned pathsById[goo_outlines::count];
static bool icon(unsigned index,Box b,Color ink) {
    if(index>goo_outlines::count) return false;
    unsigned& id=pathsById[index-1];
    if(!id) {
        CurvePath path;
        unsigned first;
        if(!goo_outlines::load(index,path) || !store.append(path,{0,0,1,1},first,true)) return false;
        id=first+1;
    }
    const float side=fminf(b.w,b.h),x=b.x+(b.w-side)*.5f,y=b.y+(b.h-side)*.5f;
    Quad q{x,y,x+side,y+side,0,1,1,0,ink};
    q.stroke={float(pathBands),float(pathBands),0,0};
    q.radius=q.border=side; q.page=id-1; q.kind=11;
    output.push_back(q);
    return true;
}
static int builds,misses,reused;
static unsigned lastGeneration;
static float lastDensity,lastX,lastY;
static int lastSlug;
// Quad passes use the first two spare model words for the inclusive
// source range. A scroll must move the entire pass together.
static void span(int index,Box clip,int first,int resource=0) {
    const int length=int(output.size())-first;
    if (!length) return;
    if (!draws.empty()) {
        auto& p=draws.back();
        if (resource!=-1 && p.resource==resource && p.clip.x==clip.x && p.clip.y==clip.y && p.clip.w==clip.w && p.clip.h==clip.h) {
            p.root[1]=float(index);
            p.count+=length;
            return;
        }
    }
    draws.push_back({clip,float(first),float(length),float(resource),{float(index),float(index)}});
}
static void model(const Command& c,const Detail& d,float turns) {
    const Box b=c.box, v=list.viewport;
    auto color=rgba(d.ink);
    auto linear=[](float x){return x<=.04045f?x/12.92f:powf((x+.055f)/1.055f,2.4f);};
    // -1 is a color snapshot. Models use the remaining negative slots.
    draws.push_back({c.visible,0,0,float(d.image-1),
        {turns*6.28318530718f,d.pitch*.01745329252f,d.zoom,b.w/b.h,linear(color.r),linear(color.g),linear(color.b),d.film,
         (2*b.x+b.w)/v.w-1,1-(2*b.y+b.h)/v.h,b.w/v.w,-b.h/v.h}});
}
}
using namespace browser_list;

static std::vector<uint8_t> stream;
static std::vector<int> bindings;
static int items, cursor;
static size_t payload;

Bytes beginList(int width,int height,int length,int bytes) {
    list.begin(width,height,length);
    details.clear(); details.reserve(length);
    labels.clear(); text.clear(); drafts.clear(); values.clear();
    retained.clear(); marks.clear(); ++builds;
    bindings.clear();
    items=length; cursor=0; payload=bytes;
    stream.resize(payload+size_t(length)*4);
    return stream.data();
}

static bool appendText(const uint8_t* p,unsigned n) {
    for(unsigned i=0;i<n;) {
        int cp=p[i++];
        if(cp>=128) {
            const int len=utf8proc_iterate(p+i-1,n-i+1,&cp);
            if(len<=0) return false;
            i+=len-1;
        }
        if(cp>65535) {
            cp-=65536;
            text.push_back(0xd800+(cp>>10));
            cp=0xdc00+(cp&1023);
        }
        text.push_back(cp);
    }
    return true;
}

// No typed views into evaluator memory. Each offset addresses an immutable
// Foil record followed by a sequence of length-prefixed UTF-8 labels.
static bool append(int index,int focusFor,const Box* position=nullptr,const Box* crop=nullptr) {
    // The low bit of each word-aligned offset denotes a current input target.
    unsigned entry;
    memcpy(&entry,stream.data()+payload+index*4,4);
    const unsigned offset=entry&~1u;
    if(offset<sizeof(GooPaint) || offset>payload || 8>payload-offset || (offset&3)) return false;
    uint64_t mask;
    memcpy(&mask,stream.data()+offset,8);
    if((mask>>(sizeof(GooPaint)/4)) || 4*__builtin_popcountll(mask)>payload-offset-8) return false;
    GooPaint p;
    memcpy(&p,stream.data(),sizeof p);
    size_t pos=offset+8;
    while(mask) {
        memcpy(reinterpret_cast<uint8_t*>(&p)+4*__builtin_ctzll(mask),stream.data()+pos,4);
        pos+=4;
        mask&=mask-1;
    }
    if(p.op>unsigned(Op::field)) return false;
    const Box box=position?*position:Box{p.x,p.y,p.w,p.h};
    const Box clip=crop?*crop:p.cw<0?list.viewport:Box{p.cx,p.cy,p.cw,p.ch};
    auto* c=list.add(index,Op(p.op),box,clip,p.shadowSigma,entry&1,p.flags&Arc,p.startTurn,p.endTurn,p.border);
    if(!c) return true;
    float edges[]={p.topLeft,p.topRight,p.bottomLeft,p.bottomRight};
    c->background(p.fill,p.stroke,p.focusStroke,p.pressedFill,p.endFill,p.fillOpacity,p.endOpacity,p.fillStop,
                  p.radius,p.border,p.shadowSigma,p.brush,p.startTurn,p.endTurn,edges);
    auto& d=details.emplace_back();
    d.effect={p.effectMode,p.effectStop,p.effectAngle,p.effectPeriod,p.effectWidth,p.effectOpacity,p.effectFrom,p.effectVia,p.effectTo,p.effectProgram};
    d.path=unsigned(p.pathIndex);
    d.flags=p.flags; d.ink=p.ink; d.hoverFill=p.hoverFill; d.hoverInk=p.hoverInk; d.focusFor=focusFor;
    d.first=int(labels.size()); d.cachedFirst=-1;
    d.face=p.face; d.align=p.align; d.size=p.size; d.spacing=p.letterSpacing; d.row=p.row;
    d.turns=p.rotateTurns; d.curve=p.curve; d.spin=p.spin; d.highlight=p.highlight;
    d.half=p.half; d.mode=p.mode; d.shimmer=p.period;
    d.angle=p.lightAngle; d.period=p.lightPeriodMs; d.scale=p.surfaceScale;
    d.pitch=p.modelPitch; d.zoom=p.modelScale; d.film=p.modelFilm;
    if((p.flags&(Editable|Choice|Range|Image|Asset)) || (p.mode&1))
        bindings.insert(bindings.end(),{index,list.count-1,int(p.flags)});
    if(c->op==Op::choice || c->op==Op::range || c->op==Op::check || c->op==Op::skip) return true;
    for(unsigned i=0;i<p.lines;++i) {
        if(pos+sizeof(GooLabel)>payload) return false;
        GooLabel line;
        memcpy(&line,stream.data()+pos,sizeof line);
        pos+=sizeof line;
        if(line.bytes>payload-pos) return false;
        float x=line.x+goo_label_shift(box.x-p.x,box.w-p.w,p.flags&End), y=line.baseline+(box.y-p.y);
        if(p.flags&Editable) {
            d.left=p.flags&Multi?box.x+(p.flags&Editor?56:8):std::isfinite(x)?x:box.x+8;
            d.baseline=p.flags&Multi?box.y+(p.flags&Editor?10:6)+p.size:std::isfinite(y)?y:box.y+(box.h+p.size*.72f)/2;
        }
        const int start=int(text.size());
        if(!appendText(stream.data()+pos,line.bytes)) return false;
        labels.push_back({start,int(text.size())-start,x,y,line.width});
        ++d.labels;
        pos+=(line.bytes+3)&~3u;
    }
    return true;
}
static bool until(int end) {
    if(cursor<0 || cursor>end || end>items) return false;
    while(cursor<end) {
        if(!append(cursor,cursor)) return false;
        ++cursor;
    }
    return true;
}
// Overlay anchors and local projections only patch the affected slots.
void shift(int at,int focusFor,float x,float y,float w,float h,float cx,float cy,float cw,float ch) {
    const Box box{x,y,w,h},clip{cx,cy,cw,ch};
    if(at>=items || !until(at) || !append(at,focusFor,&box,&clip)) cursor=-1;
    else ++cursor;
}
int mount() {return until(items)?int(bindings.size()):-1;}
const int* links() {return bindings.data();}
void attach(int slot,Field* field,double epoch) {
    details[slot].field=field;
    details[slot].epoch=epoch;
}
void control(int slot,int maximum,int value) {
    auto& d=details[slot];
    d.maximum=maximum; d.value=value;
}
void draft(int slot,int n) {
    if(values.size()<details.size()) values.resize(details.size());
    values[slot]={int(drafts.size()),n};
    drafts.insert(drafts.end(),source,source+n);
}
void asset(int slot,int image,int material) {
    details[slot].image=image;
    details[slot].material=material;
}
int pick(float x,float y) {return list.pick(x,y);}
void highlight(int before,float x,float y,float w,float h,int color) {
    if(before<0) marks.clear();
    else marks.push_back({before,{x,y,w,h},color});
}

static bool emit(float density,double now,int focus,int hover,int pressed,int keyboard,int caret,int anchor,int upstream,int reduce,int slug) {
    if(lastGeneration!=generation || lastDensity!=density || lastX!=scaleX || lastY!=scaleY || lastSlug!=slug) {
        retained.clear();
        for(auto& d:details) d.cachedFirst=-1;
        lastGeneration=generation;lastDensity=density;lastX=scaleX;lastY=scaleY;lastSlug=slug;
    }
    output.clear(); draws.clear(); moving=false;
    size_t mark=0;
    for(size_t slot=0;slot<details.size();++slot) {
        auto& d=details[slot];
        const auto& c=list.commands[slot];
        const int index=c.source;
        const Box b=c.box;
        int first=int(output.size());
        while(mark<marks.size() && marks[mark].before<index) ++mark;
        if(mark<marks.size() && marks[mark].before==index) {
            auto& m=marks[mark++];
            if(m.color<0) continue;
            Box r=m.bounds;
            output.push_back({r.x,r.y,r.x+r.w,r.y+r.h,0,0,0,0,rgba(m.color)});
        }
        const bool hot=hover==index, down=pressed==index;
        const int ink=hot && d.hoverInk>=0?d.hoverInk:d.ink;
        Color pose{},info{};
        if(d.material) {
            float angle=d.angle*.01745329252f;
            if(!reduce && d.period>0) {angle+=float(6.28318530718*fmod(now,d.period)/d.period); moving=true;}
            pose={b.x,b.y,d.scale,angle};
            info={b.w,b.h,d.material>0?1.f:0.f,d.flags&SurfaceInk?0.f:down?-1.f:hot?1.f:0.f};
        }
        auto bg=c.resolve(keyboard && focus>=0 && focus==d.focusFor,down,hot?d.hoverFill:-1);
        const double ms=reduce?0:now;
        if(d.effect.period>0 && !reduce) moving=true;
        if(d.effect.mode && !d.effect.ink()) d.effect.apply(bg,b,ms);
        const int material=d.material>0?d.material:0;
        if(bg.fill.a || bg.stroke.a || bg.kind==19) {
            if(d.material && !(d.flags&SurfaceInk)) {
                bg.kind=12; bg.fill=pose;
                bg.u0=info.r; bg.v0=info.g; bg.u1=info.b; bg.v1=info.a;
            }
            output.push_back(bg);
        }
        if(c.op==Op::choice || c.op==Op::range) {
            Quad parts[3];
            int layers=c.parts(parts,d.flags&Switch,d.flags&Radio,d.value==1,d.value==2,d.value,d.value<0,d.maximum,
                               d.flags&Inset,d.flags&Rtl,d.flags&Base,(d.flags&Disabled)||ink<0?0x828882:ink);
            output.insert(output.end(),parts,parts+layers);
        } else if(c.op==Op::check) {
            Quad q=c.base; q.kind=6; q.fill=rgba(ink,c.opacity); q.stroke={};
            output.push_back(q);
        }
        if(d.path && !icon(d.path,b,rgba(ink,c.opacity))) return false;
        span(index,c.clip,first,bg.kind==19?-1:bg.kind==12?material:0);
        first=int(output.size());
        if(c.op==Op::image && d.image) {
            const bool poster=(d.flags&Model) && d.image>0;
            float turns=poster?0:d.turns;
            if(!poster && d.spin && !reduce) {
                turns+=float(foil_input::turn(fmod(now,d.spin)/d.spin,d.curve)); moving=true;
            }
            if(d.image<0) model(c,d,turns);
            else {
                Quad q=c.base;
                q.u0=q.v0=0; q.u1=q.v1=1; q.kind=4;
                q.fill=d.flags&ImageMask?rgba(ink):Color{};
                double a=turns*6.28318530718;
                q.stroke=turns?Color{float(cos(a)),float(sin(a)),0,1}:Color{};
                output.push_back(q); span(index,c.clip,first,d.image);
            }
            continue;
        }
        if(!d.labels && !d.field) continue;
        const bool stable=!d.field && !d.shimmer && !d.material && !d.effect.period;
        if(stable && d.cachedFirst>=0) {
            auto begin=retained.begin()+d.cachedFirst;
            output.insert(output.end(),begin,begin+d.cachedCount);
            // Hover changes ink without changing glyph positions or UVs.
            if(ink!=d.cachedInk) {
                const Color tint=rgba(ink);
                for(int i=first;i<int(output.size());++i) output[i].fill=tint;
            }
            span(index,c.clip,first); ++reused;
            continue;
        }
        ++misses;
        bool surface=d.material && (d.flags&SurfaceInk);
        paint[0]=surface?pose:rgba(ink);
        paint[1]=surface?info:Color{};
        unsigned mode=surface?13:1;
        if(d.shimmer && !reduce && !surface) {
            double ms=d.mode&1?now-d.epoch:now;
            if(!(d.mode&1) || ms<d.shimmer) {
                float t=float(fmod(ms,d.shimmer)/d.shimmer), pad=d.half+b.w*.05f;
                paint[1]=rgba(d.highlight);
                paint[1].a=b.x-pad+(b.w+2*pad)*(d.mode&2?1-t:t);
                mode=9; moving=true;
            }
        }
        const int flags=d.flags|(slug?Slug:0)|(upstream?Upstream:0);
        const float top=(flags&Multi)?(flags&Editor?10:6):0;
        auto line=[&](Field* field,Unit* data,int n,float x,float baseline,float width) {
            Unit* scratch=source;
            source=n?data:scratch;
            int result=draw(field,n,d.face,d.size,density,d.spacing,x,baseline,width,b.x,b.w,b.h-(field?top:0),d.align,
                           field?flags:flags&~(Multi|Masked),field && index==focus?caret:-1,anchor,mode,d.half,d.row);
            source=scratch;
            if(result>0) output.insert(output.end(),quads,quads+result);
            return result>=0;
        };
        bool empty=false;
        if(d.field) {
            const auto value=values[slot];
            empty=!value.length;
            if(!line(d.field,empty?nullptr:drafts.data()+value.offset,value.length,d.left,d.baseline,-1)) return false;
            if(empty && !surface) paint[0]=rgba(0x737373);
        }
        if(!d.field || empty) for(int k=0;k<d.labels;++k) {
            const Label l=labels[d.first+k];
            if(l.length && !line(nullptr,text.data()+l.offset,l.length,d.field?d.left:l.x,d.field?d.baseline:l.baseline,l.width)) return false;
        }
        if(d.effect.ink()) for(int j=first;j<int(output.size());++j) d.effect.apply(output[j],b,ms);
        if(stable) {
            d.cachedFirst=int(retained.size()); d.cachedCount=int(output.size())-first; d.cachedInk=ink;
            retained.insert(retained.end(),output.begin()+first,output.end());
        }
        span(index,d.field?c.visible:c.clip,first,surface?material:0);
    }
    return true;
}

int render(float density,double now,int focus,int hover,int pressed,int keyboard,int caret,int anchor,int upstream,int reduce,int slug) {
    if(!emit(density,now,focus,hover,pressed,keyboard,caret,anchor,upstream,reduce,slug)) return -1;
    lastBatch=output.data();
    drafts.clear();
    return int(output.size());
}
const float* passes() {return reinterpret_cast<const float*>(draws.data());}
int passCount() {return int(draws.size());}
int animated() {return moving;}
int displayStats(int which) {
    return which==0?builds:which==1?misses:which==2?reused:list.count;
}

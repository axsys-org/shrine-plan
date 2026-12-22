#pragma once
#include <NoGraphicsAPIUtility/bump_allocator.hpp>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include <map>
#include <unordered_map>
#include <sstream>
#include "stage.hpp"
#include "glyph-outline.hpp"
using gpu::BumpAllocator;
using gpu::GpuCpuRange;
#include "shrine/curves.hpp"

// The Foil outline bank uses absolute M/L/Q/Z, in thousandths of an em.
// Publish each shape to Slug just once. Position, scale and ink are instances.
struct Paint {
    using Json = FoilStage::Json;
    struct Shape { float4 bounds, bands; uint32 first; };
    struct Full : std::runtime_error { Full() : std::runtime_error("Slug bank exhausted") {} };
    PathStore store;
    uint32 basePaths=0, baseCurves=0;
    std::vector<Shape> font;
    std::vector<Quad> quads;
    using Glyphs = std::unordered_map<uint32,Shape>;
    std::map<std::string,Glyphs> glyphs;

    // A few emoji exceed CurvePath's fixed scratch space. Bin each part with
    // the same bounds, then restore one sorted ray list per band so winding
    // includes every contour and the shader's early exit remains valid.
    void combine(const PathStore& parts,uint32 first) {
        constexpr unsigned stride=2*pathBands;
        std::vector<PathCurve> curves;
        curves.reserve(parts.used-store.used);
        for (uint32 i=0;i<stride;i++) {
            uint32 offset=curves.size();
            for (uint32 j=first+i;j<parts.paths*stride;j+=stride) {
                const auto& band=parts.bands.cpu[j];
                curves.insert(curves.end(),band.curves,band.curves+band.count);
            }
            uint32 axis=i/pathBands;
            auto end=[axis](const PathCurve& c) { return std::max({c.a[axis],c.b[axis],c.c[axis]}); };
            std::sort(curves.begin()+offset,curves.end(),[&](const auto& a,const auto& b){ return end(a)>end(b); });
            store.bands.cpu[first+i]={store.curves.gpu+store.used+offset,uint32(curves.size()-offset),0};
        }
        std::copy(curves.begin(),curves.end(),store.curves.cpu+store.used);
        store.used=parts.used;
        ++store.paths;
    }

    Shape publish(const CurvePath& path,const std::vector<CurvePath>& more={}) {
        if (!path.count) return {};
        float4 b{INFINITY, INFINITY, -INFINITY, -INFINITY};
        auto include=[&](const CurvePath& part) {
            for (unsigned i=0;i<part.count;i++) {
                auto& p = part.curves[i];
                for (auto v : {p.a,p.b,p.c}) {
                    b.x = std::min(b.x,v.x); b.y = std::min(b.y,v.y);
                    b.z = std::max(b.z,v.x); b.w = std::max(b.w,v.y);
                }
            }
        };
        include(path);
        for(const auto& part:more) include(part);
        if (b.x >= b.z || b.y >= b.w) return {};
        uint32 first;
        if (more.empty()) {
            if (!store.append(path,b,first,true)) throw Full();
        } else {
            // Intermediate bands reference CPU memory. Only the final ranges
            // in combine() carry GPU addresses.
            auto parts=store;
            parts.curves.gpu=parts.curves.cpu;
            if (!parts.append(path,b,first,true)) throw Full();
            uint32 scratch;
            for(const auto& part:more)
                if (!parts.append(part,b,scratch,true)) throw Full();
            combine(parts,first);
        }
        float sx=pathBands/(b.z-b.x), sy=pathBands/(b.w-b.y);
        return {b,{sx,sy,-b.x*sx,-b.y*sy},first};
    }

    void open(gpu::GpuHeap heap,const std::filesystem::path& site) {
        BumpAllocator memory(heap.range);
        store.init(memory,true);
        if (!store.bands.cpu || !store.curves.cpu) throw std::bad_alloc();
        std::ifstream file(site/"assets/paths.json");
        const auto paths=Json::parse(file);
        for (auto& d : paths) {
            std::istringstream input(d.get<std::string>());
            auto point=[&]() {
                float x,y;
                if (!(input>>x>>y)) throw std::runtime_error("Malformed outline");
                return float2{x*.001f,-y*.001f};
            };
            CurvePath path;
            float2 start{},pen{};
            char op;
            while (input>>op) {
                if (op=='M') { start=pen=point(); continue; }
                if (op!='Q' && op!='L' && op!='Z') throw std::runtime_error("Unsupported outline");
                float2 mid=op=='Q' ? point() : pen;
                float2 end=op=='Z' ? start : point();
                if (!path.add(pen,mid,end)) throw std::runtime_error("Outline too complex");
                pen=end;
            }
            font.push_back(publish(path));
        }
        basePaths=store.paths;
        baseCurves=store.used;
    }

    // Keep the published static bank. Dynamic entries can be reclaimed once
    // the driver has retired all readers of the previous generation.
    void clearPaths() {
        store.paths=basePaths;
        store.used=baseCurves;
        glyphs.clear();
        strokes.clear();
    }
    template<class Retire>
    void prepare(const FoilStage& stage,Retire retire) {
        quads.clear();
        try {
            emit(stage,stage.state.at("items"));
        } catch (const Full&) {
            retire();
            clearPaths();
            quads.clear();
            emit(stage,stage.state.at("items"));
        }
    }

    // Straight icon segments, with round caps and joins. Cache the unit
    // outline, so resizing a plate never adds a new path to the GPU bank.
    std::map<std::pair<std::string,float>,Shape> strokes;
    Shape stroke(const std::string& d,float weight) {
        auto key=std::make_pair(d,weight);
        if (auto it=strokes.find(key); it!=strokes.end()) return it->second;
        std::istringstream input(d);
        float2 a{};
        CurvePath path;
        char op;
        auto add=[&](float2 p,float2 q,float2 r) {
            if (!path.add(p,q,r)) throw std::runtime_error("Stroke too complex");
        };
        while (input>>op) {
            float2 b=a;
            if (op!='M' && op!='H' && op!='V' && op!='L') throw std::runtime_error("Unsupported stroke command");
            if (op!='V') input>>b.x;
            if (op!='H') input>>b.y;
            if (!input) throw std::runtime_error("Malformed stroke");
            float dx=b.x-a.x, dy=b.y-a.y, length=std::hypot(dx,dy);
            if (op!='M' && length>0) {
                float radius=weight*.05f/length;
                auto point=[&](float2 p,float u,float v) {
                    return float2{(p.x+radius*(u*dx-v*dy))/32, -(p.y+radius*(u*dy+v*dx))/32};
                };
                for (float dir : {-1.f,1.f}) {
                    float2 p=dir<0?a:b, q=dir<0?b:a;
                    auto start=point(q,0,dir), end=point(p,0,dir), tip=point(p,dir,0);
                    add(start,start,end);
                    add(end,point(p,dir,dir),tip);
                    add(tip,point(p,dir,-dir),point(p,0,-dir));
                }
            }
            a=b;
        }
        if (!path.count) return {};
        return strokes.emplace(std::move(key),publish(path)).first->second;
    }

    void instance(Shape shape,float x,float y,float em,float4 ink) {
        auto b=shape.bounds;
        if (!shape.bands.x || em<=0) return;
        float pad=1/em;
        float4 uv{b.x-pad,b.w+pad,b.z+pad,b.y-pad};
        quads.push_back({.bounds={x+em*uv.x,y-em*uv.y,x+em*uv.z,y-em*uv.w},
            .uv=uv,.fill=ink,.stroke=shape.bands,.radius=em,.border=0,.page=shape.first,.textured=atlasPath});
    }

    static float4 color(const std::string& hex,float alpha) {
        if (hex.empty()) return {};
        unsigned rgb=0;
        auto end=hex.data()+hex.size();
        auto [p,ec]=std::from_chars(hex.data()+1,end,rgb,16);
        if (hex[0]!='#' || (hex.size()!=7 && hex.size()!=9) || ec!=std::errc{} || p!=end)
            throw std::runtime_error("Unsupported color "+hex);
        if (hex.size()==9) { alpha*=(rgb&255)/255.f; rgb>>=8; }
        float f=alpha/255;
        return {f*(rgb>>16),f*((rgb>>8)&255),f*(rgb&255),alpha};
    }

    void emit(const FoilStage& stage,const Json& nodes,float ox=0,float oy=0,float alpha=1,int depth=0) {
        if (depth>64) throw std::runtime_error("Recursive plate");
        for (auto& n : nodes) {
            auto& kind=n.at("kind");
            if (kind=="layer" || kind=="plate") {
                float a=alpha*n.at("alpha").get<float>()*.001f;
                if (a>0) emit(stage,n.contains("items") ? n.at("items") : stage.plates.at(n.at("index").get<size_t>()),
                    ox+n.value("dx",0.f),oy+n.value("dy",0.f),a,depth+1);
                continue;
            }
            float x=ox+n.at("x").get<float>(), y=oy+n.at("y").get<float>();
            float w=n.value("w",0.f), h=n.value("h",0.f);
            auto fill=color(n.value("fill",""),alpha);
            Quad q{};
            q.fill=fill;
            if (kind=="group") {
                q.bounds={x,y,x+w,y+h};
            } else if (kind=="circle") {
                q.stroke=color(n.value("stroke",""),alpha);
                q.border=q.stroke.w ? 1 : 0;
                q.radius=w+q.border*.5f;
                q.bounds={x-q.radius,y-q.radius,x+q.radius,y+q.radius};
            } else if (kind=="path") {
                if (w!=h) throw std::runtime_error("Unsupported nonuniform stroke");
                instance(stroke(n.at("d"),n.at("weight")),x,y,w*.032f,color(n.at("stroke"),alpha));
                continue;
            } else if (kind=="glyph-band") {
                const auto& spans=stage.shape(n).spans;
                int start=n.at("start"), end=n.at("end");
                float leading=n.at("leading"), thickness=n.at("thickness");
                for (const auto& s : spans) {
                    if (s.start>=end || s.end<=start) continue;
                    float left=x+s.x, top=y+s.line*leading;
                    q.bounds={left,top,left+s.w,top+thickness};
                    quads.push_back(q);
                }
                continue;
            } else if (kind=="glyphs") {
                const auto& run=stage.shape(n).glyphs;
                float px=n.at("px"), scale=px*.001f, leading=n.at("leading");
                const std::string *face=nullptr;
                Glyphs *bank=nullptr;
                for (const auto& g : run) {
                    if (!face || *face!=g.face) {
                        face=&g.face;
                        bank=&glyphs[*face];
                    }
                    auto it=bank->find(g.id);
                    if (it==bank->end()) {
                        GlyphOutline outline(stage.typography->font(g.face),g.id);
                        it=bank->emplace(g.id,publish(outline.path,outline.more)).first;
                    }
                    instance(it->second,x+g.x*scale,y+g.line*leading+g.y*scale,px,fill);
                }
                continue;
            } else if (kind=="instances") {
                bool shared=n.contains("run");
                auto& run=shared ? stage.state.at("runs").at(n.at("run").get<std::string>()) : n;
                auto& indices=run.at("indices");
                auto& offsets=run.at("offsets");
                size_t first=n.value("first",size_t(0)), count=n.value("count",indices.size());
                float em=n.at("scale"), shift=n.value("shift",0.f);
                for (size_t i=0;i<count;i++) {
                    float dx=((shared ? em : 1)*offsets.at(first+i).get<float>()-shift)*.001f;
                    instance(font.at(indices.at(first+i).get<size_t>()),x+dx,y,em,fill);
                }
                continue;
            } else throw std::runtime_error("Unsupported native paint "+kind.dump());
            quads.push_back(q);
        }
    }
};

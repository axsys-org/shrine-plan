#pragma once
#include "goobase.hpp"
#include "mesh-metal.hpp"
namespace petafab {
#include "shrine/text.h"
}
#include <bit>

// Consume the same shaped lines as Paint. Only atlas policy differs.
struct GalleryPaint : Paint {
    using Item = goo_scene::Item;
    using Op = goo_display::Op;
    std::vector<byte> storage;
    std::vector<Atlas::Run> runs;
    std::string dir, page;
    FoilStage type;
    float leading, inset;
    petafab::goo_text::Cache cache;
    std::vector<Shape> paths;
    unsigned overrideMode=0;
    float density=1;
    Atlas *device=nullptr;
    bool full=false, animated=false;
    uint64_t epoch=0;
    // Admission and failures are local to the page. Only pixels are reusable.
    std::map<std::string,id<MTLTexture>> imageBindings;
    std::map<std::string,MeshSurface> surfaces;
    MeshBank meshes;

    explicit GalleryPaint(std::string root) : storage(PathStore::storage), dir(std::move(root)) {
        type.open(dir.c_str(),{},512);
        require(type.uses(Typography::address),"Missing gallery text provider");
        leading=type.manifest.at("leadingPercent").get<float>()*.01f;
        inset=type.manifest.at("inset");
        gpu::GpuHeap heap{{storage.data(),storage.data(),storage.size()}};
        BumpAllocator arena(heap.range);
        store.init(arena,true);
    }
    static float4 ink(unsigned c,float a=1) {
        return {((c>>16)&255)*a/255,((c>>8)&255)*a/255,(c&255)*a/255,a};
    }
    // Zero selects the original Slug outline. A positive size in physical
    // pixels requests coverage for that outline, independent of ink and origin.
    int rasterSize(const Item &i,float em) const {
        int pixels=std::clamp(int(lround(em*density)),1,448);
        return foil_input::slug(overrideMode?overrideMode:i.glyph_mode,em,pixels)?0:pixels;
    }
    using Key = petafab::goo_text::Cache::Key;
    template<class Make>
    const petafab::goo_text::Glyph *resolve(Key key,int pixels,Make make) {
        petafab::goo_text::Glyph g{};
        if(pixels) {
            key.pixels=pixels;
            if(auto hit=cache.find(key)) return hit;
            key.pixels=0;
        }
        auto outline=cache.find(key);
        if(!outline) {
            auto shape=make();
            if(shape.bands.x) {
                paths.push_back(shape);
                g.outline=unsigned(paths.size());
            }
            outline=cache.insert(key,g);
        }
        if(!pixels || !outline->outline) return outline;

        const auto &shape=paths[outline->outline-1];
        auto b=shape.bounds;
        g={};
        g.left=floor(b.x*pixels)-1;
        g.top=ceil(b.w*pixels)+1;
        g.w=ceil(b.z*pixels)+1-g.left;
        g.h=g.top-floor(b.y*pixels)+1;
        // A path wider than a page still won't fit after eviction.
        if(g.w+2>Atlas::side || g.h+2>Atlas::side) return outline;
        if(!cache.place(g,Atlas::side,Atlas::layers)) {
            full=true;
            return outline;
        }
        float unit=1.f/pixels;
        device->tiles.push_back({unsigned(g.x-1),unsigned(g.y-1),unsigned(g.w+2),unsigned(g.h+2),
            {(g.left-1)*unit,(g.top+1)*unit,unit,-unit},shape.bands,shape.first,unsigned(g.page)});
        key.pixels=pixels;
        return cache.insert(key,g);
    }
    template<class Make>
    void path(Key key,float x,float y,float em,int pixels,float4 color,Make make) {
        if(em<=0) return;
        auto a=resolve(key,pixels,make);
        if(a->outline) {
            instance(paths[a->outline-1],x,y,em,color);
        } else if(a->w && a->h) {
            float s=em/pixels;
            float x0=roundf(x*density)/density+a->left*s, y0=roundf(y*density)/density-a->top*s;
            constexpr float u=1.f/Atlas::side;
            quads.push_back({.bounds={x0,y0,x0+a->w*s,y0+a->h*s},
                .uv={a->x*u,a->y*u,(a->x+a->w)*u,(a->y+a->h)*u},.fill=color,
                .page=unsigned(a->page),.textured=atlasGlyph});
        }
    }
    void line(const Item &i,const std::string &text,float x,float y,float width,int rgb,bool document=false) {
        if(text.empty() || rgb<0 || i.size<=0) return;
        // Positions are relative to the baseline. Scrolling needs no reshaping.
        const auto &layout=document && !i.document_no_wrap
            ? type.shape(text,i.font,std::max(1L,lround(i.size)),std::max(1,int(width)))
            : type.typography->line(text,i.font);
        const float scale=i.size*.001f;
        if(!document && i.editable() && !i.input_alignment.empty()) {
            float advance=layout.lines.front().width*scale;
            if(i.input_alignment=="center") x=i.x+(i.w-advance)*.5f;
            else if(i.input_alignment=="right") x=i.x+i.w-(x-i.x)-advance;
        }
        int pixels=rasterSize(i,i.size);
        int row=-1,j=0;
        const std::string *name=nullptr;
        CTFontRef face=nullptr;
        for(const auto &g:layout.glyphs) {
            if(row!=g.line) { row=g.line; j=0; }
            float baseline=y+row*i.size*leading;
            if(document && baseline>i.y+i.h) break;
            float left=x+g.x*scale+(j++)*i.spacing;
            if(width>0 && left>=x+width) continue;
            if(!name || *name!=g.face) { name=&g.face; face=type.typography->font(*name); }
            path({size_t(face),0,g.id},left,baseline+g.y*scale,i.size,pixels,ink(rgb),[&] {
                GlyphOutline o(face,g.id);
                return publish(o.path,o.more);
            });
        }
    }
    id<MTLTexture> bitmap(Atlas &atlas,const std::string &name,goobase::Scene *material=nullptr) {
        if(name.empty() || name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_")!=std::string::npos) return nil;
        auto path=(material?"/":"/image/")+name+".rgba";
        auto [it,fresh]=imageBindings.try_emplace(path);
        if(!fresh) return it->second;
        if(material && !material->gallery->provision(name,"surface").at("ready").get<bool>()) return nil;
        it->second=atlas.images.load(atlas.gpu,dir+path,material!=nullptr);
        if(material) material->provide(name,"surface",it->second?"active":"failed");
        return it->second;
    }
    void emit(goobase::Scene &scene,Atlas &atlas,CGSize size,const std::string &pressed,const std::string &focus) {
        meshes.uploaded=meshes.draws=meshes.builds=meshes.buildTime=0;
        try {
            draw(scene,atlas,size,pressed,focus);
        } catch (const Full&) {
            full=true;
            draw(scene,atlas,size,pressed,focus);
        }
    }
    void draw(goobase::Scene &scene,Atlas &atlas,CGSize size,const std::string &pressed,const std::string &focus) {
        animated=false;
        runs.clear();
        quads.clear();
        density=size.height/scene.height;
        device=&atlas;
        if(page!=goobase::str(scene.meta.at("page"))) {
            page=scene.meta.at("page").get<std::string>();
            epoch=goobase::ns();
            imageBindings.clear(); surfaces.clear();
            meshes.collect();
        }
        if(full || cache.size()>8192 || store.paths>800 || store.used>105000) {
            full=false;
            cache.clear(); paths.clear();
            clearPaths();
            atlas.invalidate();
        }
        double ms=(goobase::ns()-epoch)*1e-6;
        float sx=size.width/scene.width,sy=size.height/scene.height;
        quads.push_back({.bounds={0,0,float(scene.width),float(scene.height)},.fill=color(scene.meta.value("background","#ffffff"),1)});
        runs.push_back({{0,0,NSUInteger(size.width),NSUInteger(size.height)},0,1,nil});
        for(int k=0;k<scene.display.count;k++) {
            auto &cmd=scene.display.commands[k];
            auto &i=scene.items[cmd.source];
            auto b=cmd.clip.intersect(scene.display.viewport);
            if(i.editable()) b=b.intersect(cmd.box);
            if(b.w<=0 || b.h<=0) continue;
            MTLScissorRect clip{NSUInteger(round(b.x*sx)),NSUInteger(round(b.y*sy)),0,0};
            clip.width=round((b.x+b.w)*sx)-clip.x;
            clip.height=round((b.y+b.h)*sy)-clip.y;
            if (!clip.width || !clip.height) continue;
            size_t first=quads.size();
            auto tile=cmd.resolve(!focus.empty() && i.id==focus,!pressed.empty() && i.id==pressed);
            if(i.effect.period>0 || i.light_period_ms>0) animated=true;
            if(i.effect.mode && !i.effect.ink()) i.effect.apply(tile,cmd.box,ms);
            if(tile.fill.a || tile.stroke.a || tile.kind==atlasGlass) quads.push_back(std::bit_cast<Quad>(tile));
            if(i.outline) {
                // Face zero is the compiled Foil outline bank. Keep its stable
                // pin index across pages, never a pointer into the mounted scene.
                const auto &pin=static_cast<const goobase::Gallery::PinnedOutline&>(*i.outline);
                float em=std::min(i.w,i.h);
                path({0,0,pin.index},i.x,i.y+(i.h+em)*.5f,em,rasterSize(i,em),
                     ink(pin.ink==~0u ? i.ink : pin.ink),[&]{ return publish(pin.path); });
            }
            id<MTLTexture> tex=nil;
            bool model=false;
            float4 rotation{};
            if(cmd.op==Op::image) {
                auto at=scene.resources.find(i.value);
                model=i.style=="model";
                float turns=i.image_turns;
                if(i.spin==Item::Spin::linear && i.spin_ms>0) {
                    turns+=fmod(ms/i.spin_ms,1.);
                    animated=true;
                }
                if(model && at!=scene.resources.end()) {
                    tex=surfaces[i.id].render(atlas,meshes,[NSString stringWithUTF8String:dir.c_str()],at->second,i,density,turns);
                } else if(!model) {
                    tex=bitmap(atlas,i.value);
                    if(turns!=0) rotation={cosf(turns*6.2831853f),sinf(turns*6.2831853f),0,1};
                }
            }
            if(tex) {
                quads.push_back({.bounds={i.x,i.y,i.x+i.w,i.y+i.h},.uv=model?float4{0,1,1,0}:float4{0,0,1,1},
                                 .fill=i.style=="image-mask"?ink(i.ink):float4{},.stroke=rotation,.radius=i.radius,.textured=atlasImage});
            } else if(cmd.op==Op::check) {
                quads.push_back({.bounds={i.x,i.y,i.x+i.w,i.y+i.h},.fill=ink(i.ink,i.fill_opacity),.textured=atlasComponentCheck});
            } else if(cmd.op==Op::choice || cmd.op==Op::range) {
                goo_display::Tile parts[3];
                int n=cmd.parts(parts,i.kind=="switch",i.kind=="radio",i.value=="true",i.value=="mixed",atoi(i.value.c_str()),
                    i.value.empty(),i.maximum,i.style=="base"||i.style=="component-slider",i.rtl,i.style=="base",i.enabled&&i.ink>=0?i.ink:0x828882);
                for(int j=0;j<n;j++) quads.push_back(std::bit_cast<Quad>(parts[j]));
            } else if(cmd.op==Op::field || (i.editable() && i.lines.empty() && !i.otp_cells)) {
                float x=i.lines.empty()?i.x+10:i.lines.front().x;
                float y=i.lines.empty()?i.y+i.h*.5f+i.size*.35f:i.lines.front().baseline;
                const auto& value=i.value.empty()?i.placeholder:i.value;
                std::string masked;
                if(i.masked && !i.value.empty()) {
                    for(unsigned char ch:i.value) if((ch&0xc0)!=0x80) masked+="•";
                }
                if(i.multiline()) { x=i.x+inset; y=i.y+inset+i.size; }
                line(i,i.masked && !i.value.empty()?masked:value,x,y,i.w-2*inset,
                     i.value.empty()?0x85858a:i.ink,i.multiline());
            } else {
                for(auto &l:i.lines) line(i,l.text,l.x,l.baseline,l.width,i.ink);
            }
            if(i.effect.ink()) for(size_t j=first;j<quads.size();++j) {
                auto glyph=std::bit_cast<goo_display::Tile>(quads[j]);
                i.effect.apply(glyph,cmd.box,ms);
                quads[j]=std::bit_cast<Quad>(glyph);
            }
            if(!i.surface_map.empty()) {
                bool sampled=i.surface_map!="prism";
                if(sampled) tex=bitmap(atlas,i.surface_map,&scene);
                if(!sampled || tex) {
                    float angle=i.light_angle*.017453293f;
                    if(i.light_period_ms>0) angle+=6.2831853f*fmod(ms/i.light_period_ms,1.);
                    float4 pose{i.x,i.y,i.surface_scale,angle};
                    float4 info{i.w,i.h,float(sampled),!i.surface_ink && i.id==pressed?-1.f:0.f};
                    for(size_t j=first;j<quads.size();++j) {
                        auto &q=quads[j];
                        if(i.surface_ink && q.textured==atlasPath) {
                            q.textured=atlasSurfacePath;
                            q.radius=i.w; q.border=i.h;
                            q.page|=unsigned(sampled)<<20;
                        } else if(i.surface_ink && q.textured==atlasGlyph) {
                            q.textured=atlasSurfaceGlyph;
                            q.stroke=info;
                        } else if(!i.surface_ink && j==first && !q.textured && tile.fill.a) {
                            q.textured=atlasSurfaceBox;
                            q.uv=info;
                        } else continue;
                        q.fill=pose;
                    }
                }
            }
            size_t count=quads.size()-first;
            auto &last=runs.back();
            if(count && tile.kind==atlasGlass) runs.push_back({clip,first,count,nil,true});
            else if (count && !last.snapshot && last.bitmap==tex && !memcmp(&clip,&last.clip,sizeof clip)) last.count+=count;
            else if(count) runs.push_back({clip,first,count,tex});
        }
    }
};

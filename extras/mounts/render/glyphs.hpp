#pragma once
#include "mesh-surface.hpp"
#include <cmath>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include <NoGraphicsAPIUtility/bump_allocator.hpp>
#include "shrine/curve_path.hpp"
#include "shrine/curves.hpp"

// Same outline cache, band layout and analytical solver as Goo's atlas.
// Keep spaces in the run so the Foil selection indices stay aligned.
struct Letter {
    float4 bounds,bands;
    float2 origin;
    float size;
    uint32 first;
};
static_assert(sizeof(Letter)==48);

struct SlugSurface : MeshSurface {
    using MeshSurface::MeshSurface;
    Storage curves;
    PathStore paths{};
    FontPaths outlines{};
    FT_Library library{};
    FT_Face face{};
    ~SlugSurface() {
        wait_idle(device);
        curves.destroy();
        if (face) FT_Done_Face(face);
        if (library) FT_Done_FreeType(library);
    }
    void openFont(const char* font) {
        curves.buffer=create_gpu_heap(device,PathStore::storage);
        check(curves.buffer.owner,"path storage");
        BumpAllocator memory(curves.buffer.range);
        paths.init(memory,true);
        check(paths.bands.cpu && paths.curves.cpu,"outline allocation");
        check(!FT_Init_FreeType(&library) && !FT_New_Face(library,font,0,&face),"Goo font");
    }
    std::vector<Letter> shape(const std::string& label,float em,std::vector<float>& stops,float centerX=0) {
        std::vector<Letter> run;
        stops={0};
        for (unsigned char c:label) {
            auto id=FT_Get_Char_Index(face,c);
            auto* path=outlines.get(paths,face,id);
            check(path && id && !FT_Load_Glyph(face,id,FT_LOAD_NO_SCALE|FT_LOAD_NO_BITMAP),"expected a quadratic outline");
            auto b=path->bounds;
            float sx=b.z>b.x?pathBands/(b.z-b.x):0,sy=b.w>b.y?pathBands/(b.w-b.y):0;
            float x=stops.back(),y=.36f*em;
            Letter letter{{x+b.x*em,y-b.w*em,x+b.z*em,y-b.y*em},
                          {sx,sy,-b.x*sx,-b.y*sy},{x,y},em,path->first};
            if (!sx || !sy) letter.bounds={1e6f,1e6f,1e6f,1e6f};
            run.push_back(letter);
            stops.push_back(x+em*face->glyph->metrics.horiAdvance/face->units_per_EM);
        }
        float center=stops.back()*.5f;
        for (auto& x:stops) x+=centerX-center;
        for (auto& g:run) { g.bounds.x-=center; g.bounds.z-=center; g.origin.x-=center; }
        return run;
    }
};

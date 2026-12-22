#pragma once
#include "shrine/curve_path.hpp"
#include <vector>
#ifdef __APPLE__
#include <CoreText/CoreText.h>
#else
#include <hb.h>
#endif

// Keep the shaping provider's exact font instance. Normalize y-up coordinates
// once so a change of size, position or ink needs only another Slug instance.
struct GlyphOutline {
    CurvePath path;
    float2 start{}, pen{};
    std::vector<CurvePath> more;

    void move(float2 p) { start = pen = p; }
    void curve(float2 mid,float2 end) {
        auto& part = more.empty() ? path : more.back();
        if (!part.add(pen,mid,end)) more.emplace_back().add(pen,mid,end);
        pen = end;
    }
    void line(float2 end) { curve(pen,end); }
    void cubic(float2 b,float2 c,float2 d) {
        // Preserve the gallery's cubic fallback. TrueType quadratics stay exact.
        auto a = pen;
        for (int j=1;j<=12;j++) {
            float t=j/12.f,u=1-t;
            line({u*u*u*a.x+3*u*u*t*b.x+3*u*t*t*c.x+t*t*t*d.x,
                  u*u*u*a.y+3*u*u*t*b.y+3*u*t*t*c.y+t*t*t*d.y});
        }
    }
#ifdef __APPLE__
    CGFloat em;
    GlyphOutline(CTFontRef font,CGGlyph glyph) : em(CTFontGetSize(font)) {
        auto outline=CTFontCreatePathForGlyph(font,glyph,nullptr);
        if (!outline) return;
        CGPathApply(outline,this,[](void *ctx,const CGPathElement *e) {
            auto &p=*static_cast<GlyphOutline *>(ctx);
            auto at=[&](int i) { return float2{float(e->points[i].x/p.em),float(e->points[i].y/p.em)}; };
            switch(e->type) {
                case kCGPathElementMoveToPoint: p.move(at(0)); break;
                case kCGPathElementAddLineToPoint: p.line(at(0)); break;
                case kCGPathElementAddQuadCurveToPoint: p.curve(at(0),at(1)); break;
                case kCGPathElementAddCurveToPoint: p.cubic(at(0),at(1),at(2)); break;
                case kCGPathElementCloseSubpath: p.line(p.start); break;
            }
        });
        CGPathRelease(outline);
    }
#else
    struct Commands {
        hb_draw_funcs_t *ops=hb_draw_funcs_create();
        Commands() {
            hb_draw_funcs_set_move_to_func(ops,[](auto*,void *p,auto*,float x,float y,void*) {
                static_cast<GlyphOutline*>(p)->move({x*.001f,y*.001f});
            },nullptr,nullptr);
            hb_draw_funcs_set_line_to_func(ops,[](auto*,void *p,auto*,float x,float y,void*) {
                static_cast<GlyphOutline*>(p)->line({x*.001f,y*.001f});
            },nullptr,nullptr);
            hb_draw_funcs_set_quadratic_to_func(ops,[](auto*,void *p,auto*,float cx,float cy,float x,float y,void*) {
                static_cast<GlyphOutline*>(p)->curve({cx*.001f,cy*.001f},{x*.001f,y*.001f});
            },nullptr,nullptr);
            hb_draw_funcs_set_cubic_to_func(ops,[](auto*,void *p,auto*,float bx,float by,float cx,float cy,float x,float y,void*) {
                static_cast<GlyphOutline*>(p)->cubic({bx*.001f,by*.001f},{cx*.001f,cy*.001f},{x*.001f,y*.001f});
            },nullptr,nullptr);
            hb_draw_funcs_set_close_path_func(ops,[](auto*,void *p,auto*,void*) {
                auto &o=*static_cast<GlyphOutline*>(p);
                if (o.start.x!=o.pen.x || o.start.y!=o.pen.y) o.line(o.start);
            },nullptr,nullptr);
            hb_draw_funcs_make_immutable(ops);
        }
        ~Commands() { hb_draw_funcs_destroy(ops); }
    };
    GlyphOutline(hb_font_t *font,hb_codepoint_t glyph) {
        static const Commands draw;
        hb_font_draw_glyph(font,glyph,draw.ops,this);
    }
#endif
};

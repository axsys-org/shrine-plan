#pragma once

#include "../../goo/host/document.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <list>
#include <map>
#include <memory>
#include <string_view>
#include <tuple>
#include <vector>

#ifdef __APPLE__
#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#else
#include <hb-ot.h>
#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/unistr.h>
#endif

namespace text_kernel {
#include <breaker.h>
}

// One font profile per stage. Runs use 1000 units/em, logical edits use
// UTF-8 byte offsets. Host UTF-16 indices never escape the provider.
class Typography {
    using Json = goo_plan::Json;
    using Path = std::filesystem::path;
    using Name = std::string;
public:
    struct Glyph { Name face; uint32_t id; float x,y; int line; };
    struct Gap { int byte,x,line; bool operator==(const Gap&) const = default; };
    struct Span { int start,end,x,w,line; bool rtl; };
    struct Line { int start,end,width; };
    struct Layout {
        std::vector<Glyph> glyphs;
        std::vector<Gap> gaps;
        std::vector<Span> spans;
        std::vector<Line> lines;
    };
#ifdef __APPLE__
    static constexpr const char *address = "/io/text/shape/coretext";
    using Handle = CTFontRef;
#else
    static constexpr const char *address = "/io/text/shape/harfbuzz";
    using Handle = hb_font_t *;
#endif
    Handle font(const Name& id) const { return fonts.at(id).get(); }

    Typography(const Path& site,const Json& profile,size_t maxLines=48)
        : limit(maxLines) {
        using goo_plan::require;
        auto valid=[](const Name& name){
            return !name.empty() && name.find_first_not_of(
              "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")==Name::npos;
        };
        for (const auto& face:profile.at("faces")) {
            Name id=face.at("id"),asset=face.at("asset");
            require(valid(id) && valid(asset) && !fonts.contains(id),"Invalid font declaration");
            auto& data=loaded[asset];
            if (!data) data=load(site/"assets/type"/(asset+".ttf"));
            fonts.emplace(id,instance(data,face.value("axes",Json::object())));
        }
        replacement=profile.at("replacement");
        require(fonts.contains(replacement) && covers(font(replacement),0xfffd),"Missing replacement font");
        for (const auto& id:profile.at("fallback")) {
            require(fonts.contains(id.get<Name>()),"Unknown fallback face");
            fallback.push_back(id);
        }
        require(!fallback.empty(),"Empty font cascade");
        if (auto preferred=profile.find("preferred");preferred!=profile.end())
            for (const auto& [key,id]:preferred->items()) {
                require(valid(key) && fonts.contains(id.get<Name>()),"Invalid script preference");
                scripts.emplace_back(script(key),id.get<Name>());
            }
    }

    const Layout& shape(const Json& spec) {
        auto& text=spec.at("text").get_ref<const Name&>();
        auto face=spec.value("face",fallback.front());
        int px=goo_plan::integer(spec.at("px"));
        int width=spec.contains("width") ? int(goo_plan::integer(spec.at("width"))) : 0;
        return shape(text,face,px,width);
    }

    // A prepared line has its breaks and baseline from Foil. Cache it at
    // one em so scaling and scrolling only change glyph placement.
    const Layout& line(const Name& text,const Name& face) {
        return shape(text,face,1000,0);
    }

    // Only an explicit shaped event needs the portable editor token.
    std::string measure(const Json& spec) {
        std::string stops;
        for(const auto &g:shape(spec).gaps) {
            if(!stops.empty()) stops+='|';
            stops+=std::to_string(g.byte)+","+std::to_string(g.x)+","+std::to_string(g.line);
        }
        return stops;
    }

private:
    using Key=std::tuple<int,int,std::string_view,std::string_view>;
    struct Entry {
        int px,width;
        Name face,text;
        Layout layout;
        Key key() const { return {px,width,face,text}; }
    };
    size_t limit;
    Plan breaker;
    std::list<Entry> cache;
    // Views borrow from stable list nodes. Remove the index before its node.
    std::map<Key,std::list<Entry>::iterator> index;
    size_t bytes=0;
    Typography(const Typography&)=delete;
    Typography& operator=(const Typography&)=delete;

public:
    const Layout& shape(const Name& text,const Name& face,int px,int width) {
        if (auto hit=index.find({px,width,face,text}); hit!=index.end()) {
            cache.splice(cache.begin(),cache,hit->second);
            return cache.front().layout;
        }
        goo_plan::require(fonts.contains(face) && px>0 && width>=0 && text.size()<=INT32_MAX,
                          "Invalid shape request for "+face);
        Layout next;
        int begin=0;
        // Keep source intervals around CRLF, LS and PS as well as empty paragraphs.
        for (int i=0;;) {
            int n=i==int(text.size()) ? 0 : text[i]=='\n' ? 1 :
                text[i]=='\r' ? (text[i+1]=='\n' ? 2 : 1) :
                text.compare(i,3,"\u2028")==0 || text.compare(i,3,"\u2029")==0 ? 3 : -1;
            if (n<0) { ++i; continue; }
            layout(next,paragraph(text.substr(begin,i-begin),begin,face),i,width,px);
            if (!n) break;
            i+=n;
            begin=i;
        }
        while (!cache.empty() && (cache.size()>=limit || bytes+text.size()>65536)) {
            index.erase(cache.back().key());
            bytes-=cache.back().text.size();
            cache.pop_back();
        }
        cache.push_front({px,width,face,text,std::move(next)});
        index.emplace(cache.front().key(),cache.begin());
        bytes+=text.size();
        return cache.front().layout;
    }

    std::vector<Name> fallback;
    Name replacement;

private:
    struct Cluster {
        int byte,next,index,level;
        Name face;
        double left=0,advance=0;
        bool rtl=false,positioned=false;
    };
    struct Paragraph {
        std::u16string text;
        std::vector<Cluster> clusters;
        int offset(int i) const { return i==int(clusters.size()) ? int(text.size()) : clusters[i].index; }
    };

#ifdef __APPLE__
#include "type-coretext.hpp"
#else
#include "type-harfbuzz.hpp"
#endif
    // Keep the source tables alive until the last face is destroyed. Core
    // Text may first read the character map during a later layout.
    std::map<Name,Asset> loaded;
    std::map<Name,Font> fonts;
    std::vector<std::pair<Script,Name>> scripts;
    // A face choice belongs to the immutable font set. Reuse common
    // one-unit clusters across edits without retaining arbitrary strings.
    std::map<std::pair<Name,char16_t>,Name> choices;
    template<class Matches, class Covers>
    Name choose(const Name& base,char16_t single,Matches matches,Covers available) {
        if (single) {
            auto it=choices.find({base,single});
            if (it!=choices.end()) return it->second;
        }
        Name face;
        for (const auto& [code,name]:scripts)
            if (matches(code) && available(name)) { face=name; break; }
        if (face.empty() && available(base)) face=base;
        if (face.empty()) for (auto& name:fallback) if (available(name)) { face=name; break; }
        if (single) {
            if (choices.size()>=2048) choices.clear();
            choices[{base,single}]=face;
        }
        return face;
    }

    // Pass measurements as a PLAN row. Borrow the result until the next
    // call, consuming all cut indices before shaping the next run.
    Value breaks(const std::vector<Cluster>& c,int a,int b,int width,int px) {
        if(!breaker) {
            Plan vm(goo_create());
            goo_plan::require(vm && !goo_kernel_open(vm.get(),text_kernel::bundle,
                sizeof text_kernel::bundle,text_kernel::hash,4),"Cannot open Foil line breaker");
            breaker=std::move(vm);
        }
        auto s=breaker.get();
        goo_begin(s,0);
        goo_nat(s,width);
        goo_nat(s,px);
        for(int i=a;i<b;++i) goo_nat(s,std::llround(c[i].advance*1000));
        goo_wrap(s,0,b-a);
        auto result=goo_run(s);
        if(!result) throw std::runtime_error(goo_error(s));
        return goo_at(result,0);
    }

    // When a ligature spans several graphemes its advance belongs to all
    // the stops it covers. Keep original byte boundaries even on fallback.
    void layout(Layout& out,Paragraph p,int last,int width,int px) {
        auto& c=p.clusters;
        std::vector<std::pair<int,int>> work{{0,int(c.size())}};
        auto logical=[&](double x) {
            double n=std::round(x*px/1000);
            goo_plan::require(n>=0 && n<=INT32_MAX,"Invalid text advance");
            return int(n);
        };
        while (!work.empty()) {
            auto [a,b]=work.back();
            work.pop_back();
            int line=int(out.lines.size());
            auto keep=out.glyphs.size();
            for (int i=a;i<b;i++) c[i].positioned=false;
            double length=render(p,a,b,[&](int j,uint32_t id,double x,double y,double origin,double advance,bool rtl) {
                auto& s=c[j];
                // A combining mark can have a negative advance before
                // its base glyph. It still occupies the same grapheme.
                if (!s.positioned) { s.left=origin; s.advance=0; s.positioned=true; }
                s.advance+=advance;
                s.rtl=rtl;
                out.glyphs.push_back({s.face,id,float(x),float(y),line});
            });
            for (int i=a;i<b;) {
                int start=i++;
                while (i<b && !c[i].positioned) ++i;
                auto& s=c[start];
                double origin=s.left,dx=std::max(0.,s.advance)/(i-start);
                for (int k=start;k<i;k++) {
                    c[k].left=origin+(s.rtl ? i-k-1 : k-start)*dx;
                    c[k].advance=dx;
                    c[k].rtl=s.rtl;
                }
            }
            if (width && b-a>1 && length*px>width*1000.) {
                auto cuts=breaks(c,a,b,width,px);
                if (unsigned n=goo_count(cuts)) {
                    int stop=b;
                    while(n) {
                        auto offset=goo_at(cuts,--n);
                        goo_plan::require(offset>0 && offset<unsigned(stop-a),"Invalid Foil text break");
                        work.emplace_back(a+int(offset),stop);
                        stop=a+int(offset);
                    }
                    work.emplace_back(a,stop);
                    out.glyphs.resize(keep);
                    continue;
                }
            }
            int x=0;
            for (int i=a;i<b;i++) {
                auto& s=c[i];
                int l=logical(s.left),r=logical(s.left+s.advance);
                bool rtl=s.rtl;
                out.gaps.push_back({s.byte,rtl?r:l,line});
                out.spans.push_back({s.byte,s.next,l,r-l,line,rtl});
                x=rtl?l:r;
            }
            if (b==int(c.size())) out.gaps.push_back({last,x,line});
            out.lines.push_back({a<b?c[a].byte:last,a<b?c[b-1].next:last,logical(length)});
        }
    }
};

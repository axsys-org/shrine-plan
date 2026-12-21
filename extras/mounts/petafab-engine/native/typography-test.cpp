// Run with a published petafab-type site. Uses its real Foil line breaker.
#include "stage.hpp"
#include <cstdio>

static void exercise(const char* site) {
    using goo_plan::require;
    FoilStage stage;
    stage.open(site);
    require(stage.uses(Typography::address),"Missing native typography capability");
    stage.send("resize",600,640);
    auto shape=[&](const char* text,int width=0,const char* face="mono",int px=20) -> const Typography::Layout& {
        return stage.shape({{"text",text},{"px",px},{"width",width},{"face",face}});
    };
    auto gaps=[&](const char* text,std::vector<int> expected) {
        std::vector<int> actual;
        for (const auto& gap:shape(text).gaps) actual.push_back(gap.byte);
        require(actual==expected,std::string("Grapheme boundaries: ")+text);
    };
    gaps("",{0});
    gaps("a\r\nb\n",{0,1,3,4,5});
    gaps("e\u0301👩‍💻",{0,3,14});
    gaps("a\U0010ffff\u0301b",{0,1,7,8});
    require(shape("a\U0010ffff\u0301b").glyphs.size()==3,"Replacement must preserve one grapheme");
    const auto& mix=shape("aאבb");
    require(mix.spans.size()==4 && mix.spans[1].rtl && mix.spans[1].x>mix.spans[2].x &&
            mix.spans[0].x<mix.spans[2].x,"Bidi spans");
    for (auto text:{"السَّلَامُ","שלום","नमस्ते","東京","👩‍💻"}) {
        const auto& run=shape(text);
        require(!run.glyphs.empty(),"Empty glyph run");
        for (auto& g:run.glyphs) require(g.id && g.face!="mono","Missing fallback glyph in "+std::string(text));
    }
    const auto& wrap=shape("1234e\u0301👩‍💻",48);
    require(wrap.lines.size()==2 && wrap.lines[1].start==4 && wrap.gaps[4].x==0,"Soft break affinity");
    require(&wrap==&shape("1234e\u0301👩‍💻",48),"Layout cache miss");
    auto stops=wrap.gaps;
    for (int i=0;i<64;i++) shape(std::to_string(i).c_str());
    require(stops==shape("1234e\u0301👩‍💻",48).gaps,"Eviction changed wrapping");
    for (auto face:{"mono","sans"}) for (auto text:{"123456789","12345678東","office e\u0301 אב 👩‍💻"})
        for (int width:{1,12,47,48,49,96}) {
            auto& run=shape(text,width,face);
            require(!run.gaps.empty() && run.gaps.back().byte==std::string_view(text).size(),
                    "Lost a grapheme during wrapping");
            for(auto& l:run.lines) require(l.start<l.end,"Empty wrapped line");
        }
    auto regular=shape("Headline",0,"sans",1000).lines.at(0).width;
    auto display=shape("Headline",0,"display",1000).lines.at(0).width;
    require(regular!=display,"Variation did not affect measurement");
    auto profile=stage.manifest.at("fontSet");
    profile["faces"][0]["axes"]["wght"]=5000;
    bool rejected=false;
    try { Typography invalid(site,profile); }
    catch (const std::runtime_error& e) { rejected=std::string(e.what()).starts_with("Invalid variation"); }
    require(rejected,"Missing font variation validation");
    stage.send("down",102,88);
    for (int w:{390,190,600}) {
        stage.send("resize",w,640);
        const auto& body=stage.state.at("items").at(2);
        require(stage.state.at("caret")==6,"Grapheme selection diverged on resize");
        require(stage.shape(body).gaps.size()==stage.state.at("stops"),"Measurement and paint diverged");
    }
    std::printf("%s passed. Headline widths %d, %d\n",Typography::address,regular,display);
}

static void gallery(const std::filesystem::path& bundle) {
    using goo_plan::require;
    FoilStage stage;
    stage.open(bundle.c_str(),{},2);
    require(stage.uses(Typography::address),"Missing gallery provider");
    auto& fonts=*stage.typography;
    const auto& profile=stage.manifest.at("fontSet");
    const std::string face="goo-Sans400",sample="e\u0301 שלום 東京 👩‍💻";
    const auto& run=fonts.line(sample,face);
    const auto stops=run.gaps;
    require(run.lines.size()==1 && run.gaps.at(1).byte==3 &&
            run.gaps.back().byte==sample.size(),"Lost prepared line boundaries");
    for (auto& g:run.glyphs)
        require(g.id && g.face!=profile.at("replacement").get_ref<const std::string&>(),"Missing gallery fallback");
    require(run.spans.at(2).rtl && run.spans.at(2).x>run.spans.at(3).x,"Gallery bidi order");
    fonts.line("interleaved","goo-Mono400");
    require(&run==&fonts.shape({{"face",face},{"text",sample},{"px",1000},{"width",0}}),
            "Prepared and requested lines must share the layout");
    for (auto& f:profile.at("faces")) fonts.line("abc",f.at("id").get<std::string>());
    require(fonts.line(sample,face).gaps==stops,"Gallery fallback changed after eviction");
    auto& doc=stage.shape("123456\n789","component-Code-default",20,48);
    require(doc.lines.size()==3 && doc.lines.at(1).start==4 && doc.lines.at(2).start==7,
            "Expected one Foil break and one hard break");
    std::printf("Gallery profile, UTF-8 stops and shared layout passed\n");
}

int main(int argc,char** argv) try {
    goo_plan::require(argc==2 || argc==3,"Expected Type site path and optional Goobase.app");
#ifdef __APPLE__
    @autoreleasepool {
        NSString *path=[NSString stringWithUTF8String:argv[1]];
        if (!path.isAbsolutePath) path=[NSHomeDirectory() stringByAppendingPathComponent:path];
        exercise(path.fileSystemRepresentation);
        if(argc==3) gallery(argv[2]);
    }
#else
    exercise(argv[1]);
    if(argc==3) gallery(argv[2]);
#endif
    return 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}

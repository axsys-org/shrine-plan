    using Font = std::shared_ptr<const __CTFont>;
    using Asset = std::shared_ptr<CGFont>;
    using Script = NSRegularExpression *;
    std::map<Handle,NSCharacterSet *> coverage;
    static Script script(const Name& key) {
        NSString *pattern=key=="Emoji" ? @"[\\p{Emoji_Presentation}\\uFE0F]" :
            [NSString stringWithFormat:@"\\p{Script=%s}",key.c_str()];
        auto patternRE=[NSRegularExpression regularExpressionWithPattern:pattern options:0 error:nil];
        goo_plan::require(patternRE!=nil,"Unknown script "+key);
        return patternRE;
    }
    bool covers(Handle f,uint32_t cp) const {
        return [coverage.at(f) longCharacterIsMember:cp];
    }
    static Asset load(const Path& path) {
        auto source=CGDataProviderCreateWithFilename(path.c_str());
        goo_plan::require(source,"Missing font "+path.string());
        Asset asset(CGFontCreateWithDataProvider(source),CGFontRelease);
        CGDataProviderRelease(source);
        goo_plan::require(bool(asset),"Invalid font "+path.string());
        return asset;
    }
    Font instance(const Asset& data,const Json& axes) {
        Font f(CTFontCreateWithGraphicsFont(data.get(),1000,nullptr,nullptr),CFRelease);
        goo_plan::require(bool(f),"Cannot open Core Text face");
        NSArray *limits=CFBridgingRelease(CTFontCopyVariationAxes(f.get()));
        if (limits.count || !axes.empty()) {
            auto values=[NSMutableDictionary dictionary];
            // Suppress Core Text's implicit optical sizing at the 1000-unit
            // em. Profiles vary only axes explicitly selected in Foil.
            for (NSDictionary *axis in limits) {
                NSNumber *identifier=axis[(__bridge NSString *)kCTFontVariationAxisIdentifierKey];
                values[identifier]=axis[(__bridge NSString *)kCTFontVariationAxisDefaultValueKey];
            }
            for (const auto& [key,value]:axes.items()) {
                uint32_t tag=0;
                for (unsigned char c:key) tag=(tag<<8)|c;
                double n=value;
                [values removeObjectForKey:@(tag)];
                for (NSDictionary *axis in limits) {
                    NSNumber *identifier=axis[(__bridge NSString *)kCTFontVariationAxisIdentifierKey];
                    if (key.size()!=4 || identifier.unsignedIntValue!=tag) continue;
                    if (n>=[axis[(__bridge NSString *)kCTFontVariationAxisMinimumValueKey] doubleValue] &&
                        n<=[axis[(__bridge NSString *)kCTFontVariationAxisMaximumValueKey] doubleValue])
                        values[identifier]=@(n);
                }
                goo_plan::require(values[@(tag)]!=nil,"Invalid variation "+key);
            }
            auto attrs=@{(__bridge NSString *)kCTFontVariationAttribute:values};
            auto desc=CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)attrs);
            f.reset(CTFontCreateCopyWithAttributes(f.get(),1000,nullptr,desc),CFRelease);
            CFRelease(desc);
            goo_plan::require(bool(f),"Cannot create font variation");
        }
        coverage[f.get()]=CFBridgingRelease(CTFontCopyCharacterSet(f.get()));
        return f;
    }

    Paragraph paragraph(const Name& raw,int byte,const Name& base) {
        Paragraph p;
        p.clusters.reserve(raw.size());
        p.text.reserve(raw.size());
        // With hard breaks already split, ASCII contains one byte per
        // grapheme. Resolve each through the same script and coverage policy.
        if(std::all_of(raw.begin(),raw.end(),[](unsigned char b){return b>=32 && b<=126;})) {
            for(unsigned char b:raw) {
                NSString *s=nil;
                auto matches=[&](Script re){
                    if(!s) s=[NSString stringWithFormat:@"%c",b];
                    return [re firstMatchInString:s options:0 range:NSMakeRange(0,1)]!=nil;
                };
                auto face=choose(base,b,matches,[&](const Name& name){return covers(font(name),b);});
                p.clusters.push_back({byte,byte+1,int(p.text.size()),0,face.empty()?replacement:face});
                p.text+=face.empty()?u'\ufffd':char16_t(b);
                ++byte;
            }
            return p;
        }
        NSString *text=[[NSString alloc] initWithBytes:raw.data() length:raw.size() encoding:NSUTF8StringEncoding];
        goo_plan::require(text!=nil,"Invalid UTF-8");
        static auto ignorables=[NSRegularExpression regularExpressionWithPattern:@"\\p{Default_Ignorable_Code_Point}" options:0 error:nil];
        for (NSUInteger i=0;i<text.length;) {
            auto range=[text rangeOfComposedCharacterSequenceAtIndex:i];
            NSString *s=[text substringWithRange:range];
            int next=byte+int([s lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
            NSRange all=NSMakeRange(0,s.length);
            NSString *visible=nil;
            auto available=[&](const Name& name) {
                if (!visible) visible=[ignorables stringByReplacingMatchesInString:s options:0 range:all withTemplate:@""];
                return [visible rangeOfCharacterFromSet:coverage.at(font(name)).invertedSet].location==NSNotFound;
            };
            auto matches=[&](Script re){ return [re firstMatchInString:s options:0 range:all]!=nil; };
            auto face=choose(base,s.length==1?[s characterAtIndex:0]:0,matches,available);
            auto start=p.text.size();
            p.clusters.push_back({byte,next,int(start),0,face.empty()?replacement:face});
            if (face.empty()) p.text+=u'\ufffd';
            else {
                p.text.resize(start+s.length);
                [s getCharacters:reinterpret_cast<unichar*>(p.text.data()+start) range:all];
            }
            byte=next;
            i=NSMaxRange(range);
        }
        return p;
    }

    template<class Emit>
    double render(Paragraph& p,int a,int b,Emit emit) {
        if (a==b) return 0;
        auto& c=p.clusters;
        int begin=p.offset(a);
        auto source=[[NSString alloc] initWithCharacters:reinterpret_cast<const unichar*>(p.text.data()+begin)
                                                 length:p.offset(b)-begin];
        auto text=[[NSMutableAttributedString alloc] initWithString:source];
        for (int i=a,j;i<b;i=j) {
            j=i+1;
            while (j<b && c[j].face==c[i].face) ++j;
            [text addAttribute:(__bridge NSString *)kCTFontAttributeName value:(__bridge id)font(c[i].face)
                         range:NSMakeRange(p.offset(i)-begin,p.offset(j)-p.offset(i))];
        }
        std::shared_ptr<const __CTLine> line(CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)text),CFRelease);
        goo_plan::require(bool(line),"Core Text shaping failed");
        auto runs=CTLineGetGlyphRuns(line.get());
        double x=0,pen=0;
        for (CFIndex r=0;r<CFArrayGetCount(runs);r++) {
            auto run=(CTRunRef)CFArrayGetValueAtIndex(runs,r);
            auto n=CTRunGetGlyphCount(run);
            std::vector<CGGlyph> glyphs(n);
            std::vector<CGPoint> positions(n);
            std::vector<CGSize> advances(n);
            std::vector<CFIndex> indices(n);
            auto range=CFRangeMake(0,n);
            CTRunGetGlyphs(run,range,glyphs.data());
            CTRunGetPositions(run,range,positions.data());
            CTRunGetAdvances(run,range,advances.data());
            CTRunGetStringIndices(run,range,indices.data());
            bool rtl=CTRunGetStatus(run)&kCTRunStatusRightToLeft;
            for (CFIndex i=0;i<n;i++) {
                auto it=std::upper_bound(c.begin()+a,c.begin()+b,indices[i]+begin,
                                        [](CFIndex k,const Cluster& s){ return k<s.index; });
                goo_plan::require(it!=c.begin()+a,"Invalid Core Text cluster");
                // Keep advances on the same 1/1000-em grid as HarfBuzz.
                double advance=std::round(advances[i].width);
                emit(int(it-c.begin()-1),glyphs[i],x+positions[i].x-pen,-positions[i].y,x,advance,rtl);
                x+=advance;
                pen+=advances[i].width;
            }
        }
        return x;
    }

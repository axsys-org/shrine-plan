    using Font = std::shared_ptr<hb_font_t>;
    using Asset = std::shared_ptr<hb_face_t>;
    using Script = int;
    static Script script(const Name& key) {
        if (key=="Emoji") return -1;
        int code=u_getPropertyValueEnum(UCHAR_SCRIPT,key.c_str());
        goo_plan::require(code>=0,"Unknown script "+key);
        return code;
    }
    static bool covers(Handle f,uint32_t cp) {
        hb_codepoint_t glyph;
        return hb_font_get_nominal_glyph(f,cp,&glyph);
    }
    static Asset load(const Path& path) {
        auto blob=hb_blob_create_from_file_or_fail(path.c_str());
        goo_plan::require(blob,"Missing font "+path.string());
        auto face=hb_face_create(blob,0);
        hb_blob_destroy(blob);
        Asset data(face,hb_face_destroy);
        goo_plan::require(hb_face_get_glyph_count(face)>0,"Empty font "+path.string());
        return data;
    }
    static Font instance(const Asset& data,const Json& axes) {
        Font f(hb_font_create(data.get()),hb_font_destroy);
        std::vector<hb_variation_t> values;
        for (const auto& [key,value]:axes.items()) {
            hb_ot_var_axis_info_t info;
            auto tag=hb_tag_from_string(key.data(),int(key.size()));
            float n=value;
            goo_plan::require(key.size()==4 && hb_ot_var_find_axis_info(data.get(),tag,&info)
                && n>=info.min_value && n<=info.max_value,"Invalid variation "+key);
            values.push_back({tag,n});
        }
        hb_font_set_variations(f.get(),values.data(),unsigned(values.size()));
        hb_font_set_scale(f.get(),1000,1000);
        return f;
    }

    Paragraph paragraph(const Name& raw,int byte,const Name& base) {
        Paragraph p;
        if (raw.empty()) return p;
        auto text=icu::UnicodeString::fromUTF8(raw);
        UErrorCode err=U_ZERO_ERROR;
        std::unique_ptr<UBreakIterator,decltype(&ubrk_close)> iter(
            ubrk_open(UBRK_CHARACTER,"und",text.getBuffer(),text.length(),&err),ubrk_close);
        std::unique_ptr<UBiDi,decltype(&ubidi_close)> bidi(ubidi_open(),ubidi_close);
        ubidi_setPara(bidi.get(),text.getBuffer(),text.length(),UBIDI_DEFAULT_LTR,nullptr,&err);
        goo_plan::require(U_SUCCESS(err),u_errorName(err));
        for (int i=0,j;(j=ubrk_next(iter.get()))!=UBRK_DONE;i=j) {
            int next=byte,preferred=UCHAR_INVALID_CODE;
            for (int k=i;k<j;) {
                auto cp=text.char32At(k);
                next+=U8_LENGTH(cp);
                if (cp==0xfe0f || u_hasBinaryProperty(cp,UCHAR_EMOJI_PRESENTATION)) preferred=-1;
                else if (k==i) preferred=u_getIntPropertyValue(cp,UCHAR_SCRIPT);
                k+=U16_LENGTH(cp);
            }
            auto available=[&](const Name& name) {
                auto f=font(name);
                for (int k=i;k<j;) {
                    auto cp=text.char32At(k);
                    if (!u_hasBinaryProperty(cp,UCHAR_DEFAULT_IGNORABLE_CODE_POINT) && !covers(f,cp)) return false;
                    k+=U16_LENGTH(cp);
                }
                return true;
            };
            auto face=choose(base,j==i+1?text.charAt(i):0,[&](int code){return code==preferred;},available);
            p.clusters.push_back({byte,next,int(p.text.size()),ubidi_getLevelAt(bidi.get(),i),face.empty()?replacement:face});
            if (face.empty()) p.text+=u'\ufffd';
            else p.text.append(text.getBuffer()+i,j-i);
            byte=next;
        }
        return p;
    }

    std::shared_ptr<hb_buffer_t> buffer{hb_buffer_create(),hb_buffer_destroy};
    template<class Emit>
    double render(Paragraph& p,int a,int b,Emit emit) {
        if (a==b) return 0;
        auto& c=p.clusters;
        std::vector<int> runs;
        std::vector<UBiDiLevel> levels;
        for (int i=a;i<b;i++) {
            if (i>a && c[i-1].face==c[i].face && c[i-1].level==c[i].level) continue;
            runs.push_back(i);
            levels.push_back(c[i].level);
        }
        std::vector<int32_t> order(runs.size());
        ubidi_reorderVisual(levels.data(),int(levels.size()),order.data());
        runs.push_back(b);
        double x=0;
        auto buf=buffer.get();
        for (int r:order) {
            int start=runs[r],end=runs[r+1],u=p.offset(start),len=p.offset(end)-u;
            bool rtl=levels[r]%2;
            hb_buffer_reset(buf);
            hb_buffer_add_utf16(buf,reinterpret_cast<const uint16_t*>(p.text.data()+u),len,0,len);
            hb_buffer_set_direction(buf,rtl?HB_DIRECTION_RTL:HB_DIRECTION_LTR);
            hb_buffer_guess_segment_properties(buf);
            hb_shape(font(c[start].face),buf,nullptr,0);
            unsigned count;
            auto glyphs=hb_buffer_get_glyph_infos(buf,&count);
            auto pos=hb_buffer_get_glyph_positions(buf,nullptr);
            int j=rtl?end-1:start;
            for (unsigned i=0;i<count;i++) {
                int index=int(glyphs[i].cluster)+u;
                if (rtl) while (j>start && c[j].index>index) --j;
                else while (j+1<end && c[j+1].index<=index) ++j;
                emit(j,glyphs[i].codepoint,x+pos[i].x_offset,-pos[i].y_offset,x,pos[i].x_advance,rtl);
                x+=pos[i].x_advance;
            }
        }
        return x;
    }

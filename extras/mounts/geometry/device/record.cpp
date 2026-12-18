// Publish a bank stride, a complete root (@root) or a named pointer's layout.
// Only the build and the optional live compiler need the Slang SDK.
#include "../../goo/host/slang-layout.hpp"
#include <iomanip>
#include <fstream>
#include <iterator>
#include <string>

using namespace shader_compiler;

// Generate the same live/field tree that the optional live compiler publishes.
// Emit data as calls so the consumer need not link the Slang SDK.
static void emit(std::ostream& out,const petafab::reflection::Member& f) {
    for (const auto* name:{&f.name,&f.type})
        out<<"    goo_str(s,"<<std::quoted(*name)<<","<<name->size()<<");\n";
    for (size_t n:{f.offset,f.size,f.stride,f.alignment,f.count})
        out<<"    goo_nat(s,"<<n<<");\n";
    for (auto& c:f.children) emit(out,c);
    out<<"    goo_wrap(s,0,"<<f.children.size()<<"); goo_wrap(s,0,8);\n";
}

int main(int argc,char** argv) {
    const bool reflect=argc>=8;
    if (!reflect && argc!=6) {
        fprintf(stderr,"usage: scene-record file include entry root header [stage member [include ...]]\n");
        return 1;
    }
    petafab::reflection::Member layout;
    std::ifstream file(argv[1]);
    std::string source((std::istreambuf_iterator<char>(file)),{});
    std::vector<const char*> flags{"-I",argv[2]};
    for (int i=8;i<argc;i++) flags.insert(flags.end(),{"-I",argv[i]});
    auto stage=SLANG_STAGE_COMPUTE;
    if (reflect) {
        if (!strcmp(argv[6],"vertex")) stage=SLANG_STAGE_VERTEX;
        else if (!strcmp(argv[6],"fragment")) stage=SLANG_STAGE_FRAGMENT;
        else if (!strcmp(argv[6],"mesh")) stage=SLANG_STAGE_MESH;
        else if (strcmp(argv[6],"compute")) return 1;
    }
    Request request{argv[1],source.c_str(),argv[3],stage,int(flags.size()),flags.data()};
    ComPtr<slang::IGlobalSession> session;
    if (SLANG_FAILED(slang::createGlobalSession(session.writeRef()))) return 1;
    size_t stride=0;
#ifdef __APPLE__
    constexpr int count=1;
    constexpr auto target=SLANG_METAL;
#else
    constexpr int count=2;
    constexpr auto target=SLANG_SPIRV;
#endif
    for (int i=0;i<count;++i) {
        Variant v;
        if (!v.compile(session,request,i!=0,target)) { v.diagnostics(); return 1; }
        auto* program=v.linked->getLayout();
        auto* type=program->findTypeByName(argv[4]);
        auto* root=type?program->getTypeLayout(type):nullptr;
        if (reflect) {
            if (!root) return 1;
            auto* layoutType=root;
            if (strcmp(argv[7],"@root")) {
                slang::TypeLayoutReflection* item=nullptr;
                for (unsigned n=0;n<root->getFieldCount();++n) {
                    auto* field=root->getFieldByIndex(n);
                    if (!strcmp(field->getName(),argv[7])) item=field->getTypeLayout();
                }
                if (!item || item->getKind()!=slang::TypeReflection::Kind::Pointer) return 1;
                layoutType=item->getElementTypeLayout();
            }
            petafab::reflection::Member next;
            if (!petafab::reflection::describeMember(layoutType,next) ||
                !next.stride || next.stride>UINT32_MAX || (i && next!=layout)) return 1;
            layout=std::move(next);
            continue;
        }
        auto* first=root && root->getFieldCount()?root->getFieldByIndex(0):nullptr;
        auto* ptr=first?first->getTypeLayout():nullptr;
        if (!ptr || first->getOffset() || ptr->getKind()!=slang::TypeReflection::Kind::Pointer) return 1;
        auto* record=ptr->getElementTypeLayout();
        if (!record || !record->getStride() || record->getStride()>UINT32_MAX ||
            (i && stride!=record->getStride())) return 1;
        stride=record->getStride();
    }
    std::ofstream out(argv[5]);
    if (reflect) {
        out << "static void push_layout(PinSession* s) {\n";
        emit(out,layout);
        out << "}\n";
    } else out << "constexpr unsigned initial_stride = " << stride << ";\n";
    out.close();
    return !out;
}

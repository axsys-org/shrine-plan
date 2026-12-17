// Publish the initial bank stride alongside the offline shader package.
// Only the build and the optional live compiler need the Slang SDK.
#include "shader_compiler.hpp"
#include <fstream>
#include <iterator>
#include <string>

using namespace shader_compiler;

int main(int argc,char** argv) {
    if (argc!=6) return 1;
    std::ifstream file(argv[1]);
    std::string source((std::istreambuf_iterator<char>(file)),{});
    const char* flags[]={"-I",argv[2]};
    Request request{argv[1],source.c_str(),argv[3],SLANG_STAGE_COMPUTE,2,flags};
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
        auto* first=root && root->getFieldCount()?root->getFieldByIndex(0):nullptr;
        auto* ptr=first?first->getTypeLayout():nullptr;
        if (!ptr || first->getOffset() || ptr->getKind()!=slang::TypeReflection::Kind::Pointer) return 1;
        auto* record=ptr->getElementTypeLayout();
        if (!record || !record->getStride() || record->getStride()>UINT32_MAX ||
            (i && stride!=record->getStride())) return 1;
        stride=record->getStride();
    }
    std::ofstream out(argv[5]);
    out << "constexpr unsigned initial_stride = " << stride << ";\n";
    out.close();
    return !out;
}

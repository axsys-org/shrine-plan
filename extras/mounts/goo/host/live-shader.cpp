// Optional compiler for a trusted local Eden session. Only the passive inbox
// sees PLAN values. The compiler owns strings, never roots or actor heaps.
#include "plan.hpp"
#include "live-data.hpp"
#include "petafab/live.h"
#include "shader_compiler.hpp"
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <memory>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace shader_compiler;
using petafab::LiveShader;
#ifdef LIVE_METAL
using Bytes = std::vector<unsigned char>;
#else
using Bytes = std::vector<uint32>;
#endif
using Package = std::array<Bytes,2>;
constexpr petafab::PipelineBinding bindings[]={
#include "live-bindings.h"
};
std::string text(Value v) {
    std::string s(goo_text(v,nullptr),0);
    if (!s.empty()) goo_text(v,s.data());
    return s;
}

// Compare the linked layouts, including the types behind GPU addresses.
// Recursion closes only against the current ancestry. Siblings still
// expand independently, so a shared type cannot hide a changed layout.
using Layout = slang::TypeLayoutReflection;
struct Path {
    slang::TypeReflection* type;
    const Path* parent;
    unsigned back() const {
        unsigned distance=1;
        for (auto* p=parent;p;p=p->parent,++distance)
            if (p->type==type) return distance;
        return 0;
    }
};
bool describe(std::ostream& out, Layout* t, std::string_view element={}, unsigned depth=0,const Path* parent=nullptr) {
    if (!t || depth>24) return false;
    using Kind=slang::TypeReflection::Kind;
    auto* type=t->getType();
    if (!type) return false;
    Path path{type,parent};
    auto k=type->getKind();
    out << '(' << unsigned(k) << ':' << t->getSize() << ':' << t->getStride() << ':' << t->getAlignment();
    if (k==Kind::Struct) {
        if (t->getName()) out << ':' << t->getName();
        if (auto n=path.back()) { out << '^' << n << ')'; return true; }
        for (unsigned i=0;i<t->getFieldCount();++i) {
            auto* f=t->getFieldByIndex(i);
            out << '/' << f->getName() << '@' << f->getOffset();
            if (f->getSemanticName()) out << ':' << f->getSemanticName() << f->getSemanticIndex();
            if (!describe(out,f->getTypeLayout(),element,depth+1,&path)) return false;
        }
    } else if (k==Kind::Array || k==Kind::Pointer || k==Kind::ConstantBuffer || k==Kind::MeshOutput) {
        if (k==Kind::MeshOutput) {
            // OutputVertices<T,N> and OutputIndices<T,N> expose N through
            // the specialization name. getElementCount() is zero for both.
            ComPtr<slang::IBlob> signature;
            if (SLANG_FAILED(type->getFullName(signature.writeRef())) || !signature) return false;
            out.write(static_cast<const char*>(signature->getBufferPointer()),signature->getBufferSize());
        }
        if (k==Kind::Array) out << ':' << t->getElementCount();
        auto* item=t->getElementTypeLayout();
        if (k==Kind::Pointer && !element.empty() && item && item->getName() && element==item->getName())
            out << "@" << element; // validated separately against the requested schema
        else if (!describe(out,item,element,depth+1,&path)) return false;
    } else if (k==Kind::Scalar || k==Kind::Vector || k==Kind::Matrix) {
        out << ':' << unsigned(type->getScalarType()) << ':' << type->getRowCount() << ':' << type->getColumnCount();
        if (k==Kind::Matrix) out << ':' << t->getMatrixLayoutMode();
    } else if (k==Kind::Resource) {
        out << ':' << unsigned(type->getResourceShape()) << ':' << unsigned(type->getResourceAccess());
        if (auto* inner=t->getElementTypeLayout()) {
            if (!describe(out,inner,element,depth+1,&path)) return false;
        } else {
            auto* result=type->getResourceResultType();
            if (!result || (result->getKind()!=Kind::Vector && result->getKind()!=Kind::Scalar)) return false;
            out << ':' << unsigned(result->getScalarType()) << ':' << result->getColumnCount();
        }
    } else if (k!=Kind::DynamicResource && k!=Kind::SamplerState) return false;
    out << ')';
    return true;
}

std::string contract(Variant& v, const char* root, SlangStage stage, std::string_view element={}) {
    auto* r=v.linked->getLayout();
    if (!r || r->getEntryPointCount()!=1) return {};
    auto* ep=r->getEntryPointByIndex(0);
    if (!ep || ep->getStage()!=stage) return {};
    std::ostringstream out;
    if (stage==SLANG_STAGE_COMPUTE || stage==SLANG_STAGE_MESH || stage==SLANG_STAGE_AMPLIFICATION) {
        SlangUInt dim[3]{};
        ep->getComputeThreadGroupSize(3,dim);
        out << dim[0] << ',' << dim[1] << ',' << dim[2];
    }
    if (root) {
        auto* named=r->findTypeByName(root);
        if (!named || !describe(out,r->getTypeLayout(named),element)) return {};
    }
    auto add=[&](slang::VariableLayoutReflection* f) {
        out << '|' << f->getBindingIndex() << ':' << f->getBindingSpace() << ':' << int(f->getCategory());
        if (f->getSemanticName()) out << ':' << f->getSemanticName() << f->getSemanticIndex();
        return describe(out,f->getTypeLayout(),element);
    };
    for (unsigned i=0;i<r->getParameterCount();++i) if (!add(r->getParameterByIndex(i))) return {};
    out << '|';
    for (unsigned i=0;i<ep->getParameterCount();++i) if (!add(ep->getParameterByIndex(i))) return {};
    if (auto* result=ep->getResultVarLayout(); result && !add(result)) return {};
    return out.str();
}

bool read_package(const std::filesystem::path& path, Bytes& bytes) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    auto size=file.tellg();
    if (!file || size<16 || size>32*1024*1024 || size%sizeof(Bytes::value_type)) return false;
    bytes.resize(size/sizeof(Bytes::value_type));
    if (!file.seekg(0).read(reinterpret_cast<char*>(bytes.data()),size)) return false;
#ifdef LIVE_METAL
    if (std::memcmp(bytes.data(),"MTLB",4)) return false;
#endif
    return true;
}

#ifdef LIVE_METAL
// The offline CLI embeds absolute filenames. The in-memory module uses live.slang.
std::string metal_source(std::istream& input) {
    std::string code,line;
    while (std::getline(input,line)) if (!line.starts_with("#line ")) code+=line+'\n';
    return code;
}
bool metallib(const std::string& source,Bytes& bytes) {
    char dir[]="/tmp/foil-shader-XXXXXX";
    if (!mkdtemp(dir)) return false;
    const auto base=std::filesystem::path(dir);
    const auto src=base/"stage.metal", air=base/"stage.air", lib=base/"stage.metallib";
    auto invoke=[](const char* const* args) {
        SDL_Process* process=SDL_CreateProcess(args,false);
        if (!process) return false;
        int status=-1;
        bool done=SDL_WaitProcess(process,true,&status);
        SDL_DestroyProcess(process);
        return done && status==0;
    };
    const char* compile[]={LIVE_XCRUN,"-sdk",LIVE_SDK,"metal","-std=metal4.0","-target",LIVE_AIR,
        "-c",src.c_str(),"-o",air.c_str(),nullptr};
    const char* link[]={LIVE_XCRUN,"-sdk",LIVE_SDK,"metallib",air.c_str(),"-o",lib.c_str(),nullptr};
    std::ofstream file(src);
    file<<source;
    file.close();
    bool ok=file && invoke(compile) && invoke(link) && read_package(lib,bytes);
    std::error_code ec;
    std::filesystem::remove_all(base,ec);
    return ok;
}
#endif

// Slang owns the physical layout. Copy only immutable metadata out of each
// compilation. The PLAN values contain no reflection objects or GPU addresses.
struct Member {
    std::string name,type;
    size_t offset=0,size=0,stride=0,alignment=0,count=0;
    bool addresses=false;
    std::vector<Member> children;
    bool operator==(const Member&) const = default;
};
using Fields=std::vector<Member>;
struct Declaration {
    std::string name,type;
    bool relocate,owned=false,network=false;
    bool operator==(const Declaration&) const = default;
};
using Schema=std::vector<Declaration>;
Schema schema(Value row) {
    Schema result;
    for (unsigned i=0;i<goo_count(row);++i) {
        auto f=goo_at(row,i);
        bool network=goo_count(f)>6 && goo_count(goo_at(f,6));
        result.push_back({text(goo_at(f,0)),text(goo_at(f,1)),goo_count(f)>3 && goo_at(f,3) && (goo_at(f,2) || network),
                          goo_count(f)>4 && goo_count(goo_at(f,4)),network});
    }
    return result;
}
std::string typeName(slang::TypeReflection* type) {
    ComPtr<slang::IBlob> name;
    if (!type || SLANG_FAILED(type->getFullName(name.writeRef())) || !name) return {};
    return {static_cast<const char*>(name->getBufferPointer()),name->getBufferSize()};
}
// Publish a single element for arrays and the pointee type for pointers.
// Offsets are relative to their container. Never follow a device address.
bool describeMember(Layout* t,Member& m,unsigned depth=0,const Path* parent=nullptr) {
    if (!t || depth>24 || (m.type=typeName(t->getType())).empty()) return false;
    using Kind=slang::TypeReflection::Kind;
    Path path{t->getType(),parent};
    m.size=t->getSize();
    m.stride=t->getStride();
    m.alignment=t->getAlignment();
    if (t->getKind()==Kind::Struct && path.back()) return true;
    auto child=[&](const char* name,size_t offset,Layout* layout) {
        Member item;
        item.name=name;
        item.offset=offset;
        if (!describeMember(layout,item,depth+1,&path)) return false;
        m.addresses|=item.addresses;
        m.children.push_back(std::move(item));
        return true;
    };
    if (t->getKind()==Kind::Pointer) {
        m.addresses=true;
        return child("*",0,t->getElementTypeLayout());
    }
    if (t->getKind()==Kind::Array) {
        m.count=t->getElementCount();
        if (!m.count || m.count>UINT32_MAX || !child("[]",0,t->getElementTypeLayout())) return false;
        m.children.front().stride=t->getElementStride(SLANG_PARAMETER_CATEGORY_UNIFORM);
    }
    if (t->getKind()==Kind::Struct) {
        for (unsigned i=0;i<t->getFieldCount();++i) {
            auto* f=t->getFieldByIndex(i);
            if (!child(f->getName(),f->getOffset(),f->getTypeLayout())) return false;
        }
    }
    return true;
}
Fields members(Layout* layout) {
    Member root;
    if (!describeMember(layout,root)) return {};
    return std::move(root.children);
}
// Names identify the logical fields. Slang determines offsets, padding,
// element sizes and the array stride. Keep the nested ABI for comparisons
// between separately compiled stages, omitting only the outer struct name.
struct Record {
    size_t stride=0;
    Fields fields;
    std::string abi;
    std::vector<LiveShader::Allocation> owned{};
    bool operator==(const Record&) const = default;
};
bool reflect(Variant& v,Layout* layout,const Schema& expected,Record& result) {
    if (!layout || expected.empty() || !layout->getStride() || layout->getStride()>UINT32_MAX ||
        layout->getFieldCount()!=expected.size()) return false;
    Record next{layout->getStride(),members(layout),{}};
    if (next.fields.size()!=expected.size()) return false;
    std::ostringstream abi;
    abi << layout->getSize() << ':' << layout->getAlignment();
    for (size_t i=0;i<expected.size();++i) {
        auto& f=next.fields[i];
        const auto& [name,type,relocate,owned,network]=expected[i];
        if (f.addresses && !relocate) {
            fprintf(stderr,"Field %s contains GPU pointers and needs a relocation expression.\n",name.c_str());
            return false;
        }
        if (f.name!=name || !f.size || f.offset>=next.stride || f.size>next.stride-f.offset) return false;
        if (type!=f.type && typeName(v.linked->getLayout()->findTypeByName(type.c_str()))!=f.type) return false;
        auto* field=layout->getFieldByIndex(i)->getTypeLayout();
        if (!describe(abi,field)) return false;
        if (owned) {
            if (field->getKind()!=slang::TypeReflection::Kind::Pointer || f.size!=sizeof(void*) ||
                f.children.size()!=1 || !f.children[0].stride || f.children[0].stride>UINT32_MAX) return false;
            next.owned.push_back({uint32(f.offset),uint32(f.children[0].stride)});
        }
    }
    next.abi=abi.str();
    if (result.stride) return result==next;
    result=std::move(next);
    return true;
}
struct Reflection {
    size_t size=0,alignment=0;
    Fields root;
    Record bank;
    void push(PinSession* s,gpu::uint32x3 threads) const {
        auto row=[&](auto& self,const Fields& fields) -> void {
            for (auto& f:fields) {
                goo_str(s,f.name.data(),f.name.size()); goo_str(s,f.type.data(),f.type.size());
                goo_nat(s,f.offset); goo_nat(s,f.size); goo_nat(s,f.stride); goo_nat(s,f.alignment);
                goo_nat(s,f.count); self(self,f.children);
                goo_wrap(s,0,8);
            }
            goo_wrap(s,0,fields.size());
        };
        goo_nat(s,size); goo_nat(s,alignment);
        goo_nat(s,threads.x); goo_nat(s,threads.y); goo_nat(s,threads.z); goo_wrap(s,0,3);
        row(row,root); goo_nat(s,bank.stride); row(row,bank.fields); goo_wrap(s,0,6);
    }
};
Layout* structure(Variant& v,const char* name) {
    auto* r=v.linked->getLayout();
    auto* t=r->findTypeByName(name);
    return t?r->getTypeLayout(t):nullptr;
}

// Copy only PLAN data on the actor thread. Resolve field names on the
// compiler worker, against the same ABI checked for both pipeline stages.
struct Leaf {
    uint32 spec,group,node,word,offset,bytes;
};
struct Images {
    std::vector<Leaf> leaves;
    struct Node {
        uint32 previous;
        std::string kind;
        struct Initial { std::string bits; uint32 index; };
        std::map<std::string,Initial> fields;
        std::vector<Leaf> writable;
        std::map<std::string,uint32> links;
        std::vector<uint32> words,edges;
        std::vector<unsigned char> bytes;
        std::vector<LiveShader::Fixup> pointers;

        bool load(Value node) {
            previous=uint32(goo_at(node,0));
            auto values=goo_at(node,1),targets=goo_at(node,2),shape=goo_at(node,3);
            kind=text(goo_at(shape,0));
            if (kind.empty()) {
                for (unsigned i=0;i<goo_count(values);++i) words.push_back(uint32(goo_at(values,i)));
                for (unsigned i=0;i<goo_count(targets);++i) edges.push_back(uint32(goo_at(targets,i)));
                return true;
            }
            auto names=goo_at(shape,1),refs=goo_at(shape,2);
            if (goo_count(names)!=goo_count(values) || goo_count(refs)!=goo_count(targets)) return false;
            for (unsigned i=0;i<goo_count(names);++i)
                if (!fields.emplace(text(goo_at(names,i)),Initial{text(goo_at(values,i)),i}).second) return false;
            for (unsigned i=0;i<goo_count(refs);++i)
                if (!links.emplace(text(goo_at(refs,i)),uint32(goo_at(targets,i))).second) return false;
            return true;
        }

        // Legacy variable-length Branch uses the same byte image and fixups.
        bool branch(const Member& t,uint32 index) {
            if (t.type!="Branch" || t.children.size()!=4) return false;
            auto& f=t.children;
            if (f[0].name!="edges" || f[1].name!="words" || f[2].name!="degree" || f[3].name!="size" ||
                f[0].children.size()!=1 || f[0].children[0].children.size()!=1 ||
                f[0].children[0].children[0].type!=t.type || f[1].children.size()!=1 ||
                f[1].children[0].type!="uint" || f[2].type!="uint" || f[3].type!="uint") return false;
            uint32 n=uint32(edges.size()),m=uint32(words.size()),base=uint32(t.stride);
            uint32 data=base+n*sizeof(void*);
            bytes.resize(data+words.size()*sizeof(uint32));
            pointers.push_back({uint32(f[0].offset),index,base});
            pointers.push_back({uint32(f[1].offset),index,data});
            memcpy(bytes.data()+f[2].offset,&n,sizeof n);
            memcpy(bytes.data()+f[3].offset,&m,sizeof m);
            for (auto target:edges) {
                pointers.push_back({base,target,0});
                base+=sizeof(void*);
            }
            if (m) memcpy(bytes.data()+data,words.data(),m*sizeof(uint32));
            return true;
        }

        bool write(const Member& m,const std::string& path,size_t at,const std::vector<Node>& nodes) {
            if (at>bytes.size() || m.size>bytes.size()-at) return false;
            if (m.count) {
                const auto& element=m.children.front();
                for (size_t i=0;i<m.count;++i)
                    if (!write(element,path+"["+std::to_string(i)+"]",at+i*element.stride,nodes)) return false;
                return true;
            }
            if (m.children.size()==1 && m.children.front().name=="*") {
                auto it=links.find(path);
                if (it!=links.end()) {
                    auto target=it->second;
                    if (target>=nodes.size() || nodes[target].kind!=m.children.front().type ||
                        m.size!=sizeof(void*)) return false;
                    pointers.push_back({uint32(at),target,0});
                    links.erase(it);
                    return true;
                }
                // Only an explicit zero may stand in for a pointer.
                if (!fields.contains(path) || !fields.at(path).bits.empty()) return false;
            } else if (!m.children.empty()) {
                for (auto& child:m.children)
                    if (!write(child,path.empty()?child.name:path+"."+child.name,at+child.offset,nodes)) return false;
                return true;
            }
            auto it=fields.find(path);
            if (it==fields.end() || it->second.bits.size()>m.size || !m.size) return false;
            auto& value=it->second;
            memcpy(bytes.data()+at,value.bits.data(),value.bits.size());
            if (m.children.empty() && !m.addresses && !((at|m.size)%4) && m.size<=256)
                writable.push_back({0,0,0,value.index,uint32(at),uint32(m.size)});
            fields.erase(it);
            return true;
        }
    };
    struct Group {
        uint32 source;
        std::vector<Node> nodes;
        std::vector<LiveShader::Block> blocks;
    };
    std::vector<Group> input;
    std::vector<LiveShader::Image> groups;
    bool valid=true;
    void load(Value row) {
        for (unsigned i=0;i<goo_count(row);++i) {
            auto group=goo_at(row,i), nodes=goo_at(group,1);
            auto& image=input.emplace_back();
            image.source=uint32(goo_at(group,0));
            image.nodes.resize(goo_count(nodes));
            for (unsigned j=0;j<image.nodes.size();++j)
                if (!image.nodes[j].load(goo_at(nodes,j))) { valid=false; return; }
        }
    }
    bool pack(const Record& record,const Schema& schema) {
        if (!valid || input.size()!=record.owned.size()) return false;
        for (size_t i=0;i<schema.size();++i) if (schema[i].owned) {
            auto& image=input[groups.size()];
            auto& nodes=image.nodes;
            if (schema[i].network!=!nodes.empty()) return false;
            const auto& root=record.fields[i].children.front();
            std::map<std::string,const Member*> types;
            auto index=[&](auto&& self,const Member& m)->void {
                if (m.children.empty()) return;
                if (m.children.front().name=="*" && !m.children.front().children.empty())
                    types.emplace(m.children.front().type,&m.children.front());
                for (const auto& child:m.children) self(self,child);
            };
            index(index,record.fields[i]);
            for (uint32 j=0;j<nodes.size();++j) {
                auto& n=nodes[j];
                if (n.kind.empty()) {
                    if (!nodes.front().kind.empty() || !n.branch(root,j)) return false;
                } else {
                    if (root.type!=nodes.front().kind || !types.contains(n.kind)) return false;
                    const auto& type=*types.at(n.kind);
                    n.bytes.resize(type.stride);
                    if (!n.write(type,"",0,nodes) || !n.fields.empty() || !n.links.empty()) return false;
                }
                for (auto l:n.writable)
                    leaves.push_back({uint32(i),uint32(groups.size()),j,l.word,l.offset,l.bytes});
                image.blocks.push_back({n.previous,{n.bytes.data(),n.bytes.size()},n.pointers});
            }
            groups.push_back({image.source,image.blocks});
        }
        return true;
    }
};
struct Delta {
    bool present=false;
    Value key=0,group=0,node=0,offset=0,width=0;
    std::string bits;
};
struct Job {
    Value generation=0,revision=0;
    std::string source;
    Value layer=0;
    Schema fields;
    std::string migration;
    Images images{};
};
struct Candidate {
    Delta delta;
    Value revision=0;
    gpu::PSO *pso=nullptr,*consumer=nullptr,*transfer=nullptr;
    const char* status="failed";
    Package code,reader;
    std::string web;
    Value layer=0,observed=0;
    Reflection reflected,peer;
    Images images{};
};

// Only compiler threads borrow the SDK. Each edit still creates fresh
// modules. The final worker releases the standard library and its caches.
struct SlangSDK {
    std::mutex use;
#ifdef LIVE_METAL
    ComPtr<slang::IGlobalSession> sessions[1];
#else
    ComPtr<slang::IGlobalSession> sessions[2];
#endif
    static std::shared_ptr<SlangSDK> acquire() {
        static std::mutex init;
        static std::weak_ptr<SlangSDK> cached;
        std::lock_guard lock(init);
        if (auto active=cached.lock()) return active;
        auto next=std::make_shared<SlangSDK>();
        for (auto& session:next->sessions)
            if (SLANG_FAILED(slang::createGlobalSession(session.writeRef()))) return {};
        cached=next;
        return next;
    }
};

struct Compiler {
    LiveShader& link;
    LiveShader::Build build;
    GooActor* actor=nullptr;
    std::string name,entry,root,original,fragment;
    petafab::Pipeline pipeline{};
    SlangStage stage{};
    Bytes fixedVertex;
    std::string address,element,member;
    std::vector<Schema> schemas;
    Value layer=0,settled=0;
    Reflection active;
    std::atomic<bool> verified=false;
    gpu::uint32x3 threads{1,1,1};
    std::shared_ptr<SlangSDK> sdk;
    std::array<std::string,2> abi[2];
    std::mutex mutex;
    std::condition_variable cv;
    bool stopping=false;
    Job latest;
    Value generation=0,requested=0;
    Candidate ready;
    Package installed;
#ifdef LIVE_METAL
    std::filesystem::path metalFiles[2];
#endif
    std::filesystem::path webFile;
    std::string webABI, publication;
    std::atomic<bool> reporting=false;
    std::atomic<bool> available=false;
    std::thread worker;
    std::atomic<unsigned> built=0,compilations=0,builds=0;
    std::vector<Leaf> leaves;
    goo_live::Usage usage;
    unsigned discarded=0, accepted=0;

    Compiler(LiveShader& host,LiveShader::Build make):link(host),build(make) {}
    ~Compiler() {
        goo_actor_close(actor);
        { std::lock_guard lock(mutex); stopping=true; }
        cv.notify_one();
        if (worker.joinable()) worker.join();
        drop(ready);
        fprintf(stderr,"Shader %s built=%u handed_off=%u discarded=%u\n",name.c_str(),built.load(),accepted,discarded);
    }
    void drop(Candidate& c) {
        if (c.pso) { link.discard(c.pso); ++discarded; }
        if (c.consumer) link.discard(c.consumer);
        if (c.transfer) link.discard(c.transfer);
        c={};
    }
    void wake() {
        SDL_Event event{};
        event.type=link.event;
        SDL_PushEvent(&event);
    }
    static void receive(void* ctx, Value v) {
        auto& c=*static_cast<Compiler*>(ctx);
        Job job{goo_at(v,0),goo_at(v,1),text(goo_at(v,2)),goo_at(v,3),schema(goo_at(v,4)),text(goo_at(v,5))};
        if (goo_count(v)>6) job.images.load(goo_at(v,6));
        Delta d;
        if (goo_count(v)>7) {
            auto row=goo_at(v,7);
            if (goo_count(row)==6)
                d={true,goo_at(row,0),goo_at(row,1),goo_at(row,2),goo_at(row,3),goo_at(row,4),text(goo_at(row,5))};
        }
        // Drop the publication root as soon as the owned copy is complete.
        goo_actor_next(c.actor,false);
        goo_actor_next(c.actor,false);
        {
            std::lock_guard lock(c.mutex);
            if (!c.generation) c.generation=job.generation;
            if (c.generation!=job.generation || job.revision<=c.requested) return;
            c.requested=job.revision;
            // Foil serializes writes behind the previous installation.
            if (d.present) {
                c.ready.revision=job.revision;
                c.ready.delta=std::move(d);
                c.available=true;
            } else c.latest=std::move(job);
        }
        if (d.present) c.wake();
        else c.cv.notify_one();
    }

    bool compile_stage(const std::string& source, Bytes& bytes, bool initial, unsigned part,
                       const Schema& expected,Reflection& info, Record* prior=nullptr) {
        if (source.find('\0')!=std::string::npos) return false;
        ++compilations;
        const char* flags[]={"-I", LIVE_ATLAS, "-I", LIVE_API, "-I", LIVE_UTILITY};
        Request req{"live.slang",source.c_str(),part?fragment.c_str():entry.c_str(),part?SLANG_STAGE_FRAGMENT:stage,6,flags};
        if (prior) { req.entry="migrateMain"; req.stage=SLANG_STAGE_COMPUTE; }
#ifdef LIVE_METAL
        Variant v[1];
        if (!v[0].compile(sdk->sessions[0],req,false,SLANG_METAL)) { v[0].diagnostics(); return false; }
#else
        Variant v[2];
        bool success[2]{};
        auto run=[&](int i) {
            success[i]=v[i].compile(sdk->sessions[i],req,i!=0) && validate(v[i]);
        };
        std::jthread other(run,1);
        run(0);
        other.join();
        for (int i=0;i<2;++i) if (!success[i]) { v[i].diagnostics(); return false; }
#endif
        for (unsigned i=0;i<std::size(v);++i) {
            if (prior) {
                auto* args=structure(v[i],"Transfer");
                if (!args || args->getSize()!=32+sizeof(void*)*info.bank.owned.size() ||
                    args->getFieldCount()!=6+info.bank.owned.size() || !prior->stride ||
                    !reflect(v[i],args->getFieldByIndex(0)->getTypeLayout()->getElementTypeLayout(),schemas[layer],*prior) ||
                    !reflect(v[i],args->getFieldByIndex(1)->getTypeLayout()->getElementTypeLayout(),expected,info.bank))
                    return false;
                unsigned slot=6;
                for (size_t j=0;j<expected.size();++j) if (expected[j].owned) {
                    auto* ptr=args->getFieldByIndex(slot);
                    Member linked;
                    if (ptr->getOffset()!=32+(slot-6)*sizeof(void*) ||
                        "owned_"+expected[j].name!=ptr->getName() ||
                        !describeMember(ptr->getTypeLayout(),linked) ||
                        linked.type!=info.bank.fields[j].type || linked.children!=info.bank.fields[j].children) return false;
                    ++slot;
                }
                SlangUInt dim[3]{};
                v[i].linked->getLayout()->getEntryPointByIndex(0)->getComputeThreadGroupSize(3,dim);
                if (dim[0]!=128 || dim[1]!=1 || dim[2]!=1) return false;
                continue;
            }
            auto layout=contract(v[i],root.c_str(),req.stage,element);
            auto* args=structure(v[i],root.c_str());
            if (!args || layout.empty()) return false;
            if (!part && !i) {
                info.size=args->getSize();
                info.alignment=args->getAlignment();
                info.root=members(args);
            }
            if (!element.empty()) {
                // A standalone layout may include trailing padding in getSize().
                // The actual pointer's element layout determines the bank ABI.
                auto* pointer=args->getFieldCount()?args->getFieldByIndex(0):nullptr;
                auto* type=pointer?pointer->getTypeLayout():nullptr;
                auto* record=type && type->getKind()==slang::TypeReflection::Kind::Pointer
                    ? type->getElementTypeLayout() : nullptr;
                if (!record || !record->getName() || element!=record->getName() ||
                    member!=pointer->getName() || pointer->getOffset()!=0 ||
                    !reflect(v[i],record,expected,info.bank)) {
                    fprintf(stderr,"Resource schema mismatch %s (%s)\n",name.c_str(),element.c_str());
                    return false;
                }
            }
            if (!initial && abi[part][i]!=layout) {
                fprintf(stderr,"Incompatible shader interface for %s (%s)\n",name.c_str(),root.c_str());
                return false;
            }
            if (initial) abi[part][i]=std::move(layout);
        }
        if (!prior && initial && !part && (stage==SLANG_STAGE_COMPUTE || stage==SLANG_STAGE_MESH)) {
            SlangUInt dim[3]{};
            v[0].linked->getLayout()->getEntryPointByIndex(0)->getComputeThreadGroupSize(3,dim);
            if (dim[0]!=pipeline.width || dim[1]!=1 || dim[2]!=1) return false;
            threads={uint32(dim[0]),uint32(dim[1]),uint32(dim[2])};
        }
#ifdef LIVE_METAL
        std::string msl(static_cast<const char*>(v[0].code->getBufferPointer()),v[0].bytes);
        if (!initial) return metallib(msl,bytes);
        std::ifstream file(metalFiles[part]);
        std::istringstream generated(msl);
        if (!file || metal_source(file)!=metal_source(generated)) return false;
        bytes=installed[part];
#else
        bytes={0x5341474e,1,v[0].bytes,v[1].bytes};
        for (auto& part:v) bytes.insert(bytes.end(),part.words,part.words+part.bytes/4);
#endif
        return true;
    }
    // Optional local preview. The native pipeline and the browser share one
    // accepted revision. Only the worker touches the filesystem.
    bool webgpu(const std::string& source, std::string& wgsl, bool initial) {
        if (webFile.empty()) return true;
        const char* flags[]={"-I", LIVE_ATLAS, "-I", LIVE_API, "-I", LIVE_UTILITY};
        Request req{"live.slang",source.c_str(),entry.c_str(),stage,6,flags};
        Variant v;
        if (!v.compile(sdk->sessions[0],req,false,SLANG_WGSL)) { v.diagnostics(); return false; }
        auto layout=contract(v,nullptr,stage);
        if (layout.empty() || (!initial && layout!=webABI)) {
            fprintf(stderr,"Incompatible WebGPU interface for %s\n",name.c_str());
            return false;
        }
        if (initial) webABI=std::move(layout);
        wgsl.assign(static_cast<const char*>(v.code->getBufferPointer()),v.bytes);
        return true;
    }
    void publish(const std::string& source) {
        auto tmp=webFile;
        tmp+=".tmp";
        std::ofstream file(tmp,std::ios::binary);
        file.write(source.data(),source.size());
        file.close();
        std::error_code ec;
        if (file) std::filesystem::rename(tmp,webFile,ec);
        if (!file || ec) fprintf(stderr,"Cannot publish WebGPU preview for %s\n",name.c_str());
    }
    static gpu::ByteSpan data(const Bytes& bytes) {
        return {bytes.data(),bytes.size()*sizeof(Bytes::value_type)};
    }
    gpu::PSO* create(const Package& code) {
        gpu::ShaderStage first{.code=data(code[0]),.entry_point=entry.c_str(),.threadgroup_size=threads};
        gpu::ShaderStage second{};
        if (!fragment.empty()) second={.code=data(code[1]),.entry_point=fragment.c_str()};
        if (!fixedVertex.empty()) {
            second=first;
            first={.code=data(fixedVertex),.entry_point="vertexMain"};
        }
        ++builds;
        return build(pipeline,link.device,first,second,link.format);
    }
    bool compile(const std::string& source, Package& code, bool initial,const Schema& fields,Reflection& info) {
        return compile_stage(source,code[0],initial,0,fields,info) &&
               (fragment.empty() || compile_stage(source,code[1],initial,1,fields,info));
    }
    Compiler* reader() const {
        return link.reader ? static_cast<Compiler*>(link.reader->host) : nullptr;
    }
    bool prepare(Job& job,Candidate& next) {
        const bool migrate=!job.migration.empty();
        const bool dataOnly=migrate && job.source.empty();
        const auto id=job.layer;
        if (schemas.empty() ? (id || migrate || !job.fields.empty()) :
            (id>=schemas.size() || job.fields!=schemas[id])) return false;
        Value before;
        Record previous;
        {
            std::lock_guard lock(mutex);
            before=layer;
            previous=active.bank;
            if ((before!=id)!=(migrate && !dataOnly)) return false;
        }
        auto* peer=reader();
        if (migrate) {
            if (!peer || !peer->verified || peer->address!=address || schemas!=peer->schemas) return false;
            std::lock_guard lock(peer->mutex);
            if (peer->requested!=peer->settled || peer->layer!=before || peer->active.bank!=previous) return false;
            next.observed=peer->requested;
        }
        Bytes kernel;
        {
            std::lock_guard lock(sdk->use);
            if (dataOnly) next.reflected.bank=previous;
            else {
                if (!compile(job.source,next.code,false,job.fields,next.reflected) ||
                    !webgpu(job.source,next.web,false)) return false;
                if (!migrate && next.reflected.bank!=previous) return false;
                if (migrate && (!peer->compile(job.source,next.reader,false,job.fields,next.peer) ||
                    next.peer.bank!=next.reflected.bank)) return false;
            }
            if (migrate && !compile_stage(job.migration,kernel,false,0,job.fields,next.reflected,&previous)) return false;
        }
        if (migrate && !job.images.pack(next.reflected.bank,job.fields)) {
            fprintf(stderr,"Invalid graph fields or pointer targets for %s\n",name.c_str());
            return false;
        }
        next.layer=id;
        {
            std::lock_guard lock(mutex);
            if (stopping || requested!=job.revision || layer!=before) return false;
            if (!migrate && next.code==installed) { next.status="unchanged"; return true; }
        }
        if (migrate) {
            ++builds;
            next.transfer=build({petafab::Pipeline::compute,0,0,0,128},link.device,
                {.code=data(kernel),.entry_point="migrateMain",.threadgroup_size={128,1,1}},{},gpu::Format::undefined);
            if (!next.transfer) return false;
            if (dataOnly) { next.status="installed"; return true; }
            if (!(next.consumer=peer->create(next.reader))) return false;
        }
        next.pso=create(next.code);
        if (!next.pso) return false;
        ++built;
        next.status="installed";
        return true;
    }
    void run() {
        Package baseline;
        std::string web;
        sdk=SlangSDK::acquire();
        bool ok=false;
        Reflection originalLayout;
        if (sdk) {
            std::lock_guard lock(sdk->use);
            ok=compile(original,baseline,true,schemas.empty()?Schema{}:schemas.front(),originalLayout)
                && baseline==installed && webgpu(original,web,true);
        }
        if (!ok) fprintf(stderr,"Shader baseline mismatch for %s. Rebuild the package.\n",name.c_str());
        else {
            if (!web.empty()) publish(web);
            fprintf(stderr,"Shader ready: %s\n",name.c_str());
        }
        {
            std::lock_guard lock(mutex);
            active=std::move(originalLayout);
            verified=ok;
            if (!requested) {
                ready.status=ok?"original":"failed";
                available=true;
            }
        }
        wake();
        baseline={};
        for (;;) {
            Job job;
            {
                std::unique_lock lock(mutex);
                cv.wait(lock,[&]{ return stopping || latest.revision || !publication.empty(); });
                if (!publication.empty()) {
                    auto source=std::exchange(publication,{});
                    lock.unlock();
                    publish(source);
                    continue;
                }
                if (stopping) { sdk.reset(); return; }
                job=std::exchange(latest,{});
            }
            if (SDL_getenv("PETAFAB_SHADER_TRACE"))
                fprintf(stderr,"Shader compiling %llu\n",(unsigned long long)job.revision);
            auto start=SDL_GetTicksNS();
            Candidate next;
            next.revision=job.revision;
            if (ok && prepare(job,next)) next.images=std::move(job.images);
            fprintf(stderr,"Shader candidate %llu %.2f ms\n",(unsigned long long)job.revision,(SDL_GetTicksNS()-start)*1e-6);
            Candidate old;
            {
                std::lock_guard lock(mutex);
                if (stopping || requested!=job.revision) old=std::move(next);
                else {
                    old=std::exchange(ready,std::move(next));
                    available=true;
                }
            }
            drop(old);
            wake();
        }
    }

    void report(const char* status) {
        auto* s=goo_actor_begin(actor);
        goo_nat(s,settled);
        goo_str(s,status,std::strlen(status));
        goo_nat(s,(installed[0].size()+installed[1].size())*sizeof(Bytes::value_type));
        goo_nat(s,layer);
        if (!strcmp(status,"written")) {
            // The actor retains the installed schema and its pinned writers.
            goo_nat(s,0);
            goo_nat(s,0);
        } else {
            active.push(s,threads);
            for (auto l:leaves) {
                for (auto n:{l.spec,l.group,l.node,l.word,l.offset,l.bytes}) goo_nat(s,n);
                goo_wrap(s,0,6);
            }
            goo_wrap(s,0,leaves.size());
        }
        for (auto n:{usage.records,usage.root_bytes,usage.nodes,usage.node_bytes,usage.heaps,usage.reserved,
                     usage.writes,usage.transferred,usage.last_bytes,usage.migrations}) goo_nat(s,n);
        goo_nat(s,compilations.load()); goo_nat(s,builds.load()); goo_wrap(s,0,12);
        reporting=true;
        goo_actor_send(actor,7,[](void* ptr,Value) {
            auto& self=*static_cast<Compiler*>(ptr);
            self.reporting=false;
            self.wake();
        });
    }
    static gpu::PSO* take(void* ctx) {
        auto& c=*static_cast<Compiler*>(ctx);
        if (!c.available || c.reporting) return nullptr;
        auto start=SDL_GetTicksNS();
        Candidate item;
        Compiler* coupled=nullptr;
        {
            std::unique_lock lock(c.mutex);
            if (c.ready.revision!=c.requested) return nullptr;
            auto* device=static_cast<goo_live::Binding*>(c.link.owner);
            auto& d=c.ready.delta;
            if (d.present && device && d.key<c.leaves.size()) {
                const auto& l=c.leaves[d.key];
                if (d.group==l.group && d.node==l.node && d.offset==l.offset && d.width==l.bytes &&
                    d.bits.size()<=l.bytes) {
                    d.bits.resize(l.bytes,0);
                    if (device->write(device->context,{l.group,l.node,l.offset,{d.bits.data(),l.bytes}})) {
                        c.ready.status="written";
                        c.usage=device->usage(device->context);
                    }
                }
            }
            bool transfer=c.ready.transfer;
            if (c.ready.transfer && (c.ready.pso || !strcmp(c.ready.status,"installed"))) {
                auto& peer=*c.reader();
                if (peer.reporting || peer.link.count==4) return nullptr;
                std::lock_guard other(peer.mutex);
                LiveShader::Transfer tx{c.address.c_str(),uint32(c.active.bank.stride),uint32(c.ready.reflected.bank.stride),
                                        128,c.ready.transfer,c.ready.consumer,c.ready.reflected.bank.owned,c.ready.images.groups};
                if (peer.requested!=c.ready.observed || !c.link.migrate || !c.link.migrate(c.link.owner,tx)) {
                    c.drop(c.ready);
                    c.ready.revision=c.requested;
                } else if (!c.ready.pso) {
                    c.ready.transfer=nullptr; // Same layout, both pipelines stay installed.
                } else {
                    c.ready.transfer=c.ready.consumer=nullptr;
                    peer.installed.swap(c.ready.reader);
                    peer.layer=c.ready.layer;
                    peer.active=std::move(c.ready.peer);
                    peer.settled=++peer.requested;
                    peer.available=false;
                    ++peer.built;
                    ++peer.accepted;
                    coupled=&peer;
                }
            }
            if (transfer && !strcmp(c.ready.status,"installed")) {
                c.leaves=std::move(c.ready.images.leaves);
                if (device) c.usage=device->usage(device->context);
            }
            item=std::exchange(c.ready,{});
            c.available=false;
            c.settled=item.revision;
            if (item.pso) {
                ++c.accepted;
                c.installed.swap(item.code);
                c.active=std::move(item.reflected);
                c.layer=item.layer;
            }
            if (!item.web.empty() && (item.pso || !strcmp(item.status,"unchanged"))) {
                c.publication=std::move(item.web);
                c.cv.notify_one();
            }
        }
        if (coupled) coupled->report("coupled");
        c.report(item.status);
        auto* result=std::exchange(item.pso,nullptr);
        if (item.transfer || item.consumer) c.drop(item);
        fprintf(stderr,"Shader %s %llu %s handoff_us=%.2f\n",c.name.c_str(),
                (unsigned long long)c.settled,item.status,(SDL_GetTicksNS()-start)*1e-3);
        return result;
    }
};
}

// Fixed-vertex hosts can start directly from the published package.
extern "C" gpu::PSO* shrine_pipeline_initial(void* host) {
    auto& c=*static_cast<Compiler*>(host);
    return c.fixedVertex.empty() ? nullptr : c.create(c.installed);
}

extern "C" void* shrine_pipeline_open(LiveShader* link,void* runtime,const char* path,LiveShader::Build build) {
    if (!path || !build) return nullptr;
    std::filesystem::path asset(path);
    const petafab::PipelineBinding* spec=nullptr;
    for (auto& binding:bindings) if (asset.filename()==binding.asset) {
        if (spec) return nullptr;
        spec=&binding;
    }
    if (!spec) return nullptr;
    const char* name=spec->name;
    auto c=std::make_unique<Compiler>(*link,build);
    if (!read_package(asset,c->installed[0])) return nullptr;
    c->name=name;
    c->actor=goo_actor_open(static_cast<GooRuntime*>(runtime),name,c.get(),Compiler::receive);
    if (!c->actor) return nullptr;
    goo_actor_begin(c->actor);
    auto def=goo_actor_send(c->actor,0,nullptr);
    if (goo_count(def)!=8 || text(goo_at(def,0))!=name || text(goo_at(def,5))!=asset.filename()) return nullptr;
    auto kind=text(goo_at(goo_at(def,1),0));
    c->pipeline=spec->pipeline;
    const char* stage=kind.c_str();
    c->stage=!strcmp(stage,"fragment") ? SLANG_STAGE_FRAGMENT : !strcmp(stage,"compute") ? SLANG_STAGE_COMPUTE :
        !strcmp(stage,"vertex") ? SLANG_STAGE_VERTEX : !strcmp(stage,"mesh") ? SLANG_STAGE_MESH :
        !strcmp(stage,"amplification") ? SLANG_STAGE_AMPLIFICATION : SLANG_STAGE_NONE;
    if (c->stage==SLANG_STAGE_NONE) return nullptr;
    if (const char* dir=SDL_getenv("PETAFAB_WEBGPU_DIR"); dir && *dir && c->stage==SLANG_STAGE_FRAGMENT)
        c->webFile=std::filesystem::path(dir)/(asset.filename().string()+".wgsl");
    c->entry=text(goo_at(def,2));
    c->root=text(goo_at(def,3));
    c->original=text(goo_at(def,4));
    c->fragment=text(goo_at(def,6));
    if (c->entry!=spec->entry || c->fragment!=spec->pixel) return nullptr;
    auto bank=goo_at(def,7), variants=goo_at(bank,3);
    c->address=text(goo_at(bank,0));
    c->element=text(goo_at(bank,1));
    c->member=text(goo_at(bank,2));
    for (unsigned i=0;i<goo_count(variants);++i) c->schemas.push_back(schema(goo_at(goo_at(variants,i),1)));
    if (c->stage==SLANG_STAGE_FRAGMENT && (!link->vertex || !read_package(link->vertex,c->fixedVertex))) return nullptr;
#ifdef LIVE_METAL
    c->metalFiles[0]=asset.string()+".metal";
    c->metalFiles[1]=std::filesystem::path(asset).replace_extension(".fragment").string()+".metal";
#endif
    if (!c->fragment.empty() && !read_package(asset.replace_extension(".fragment"),c->installed[1])) return nullptr;
    link->take=Compiler::take;
    link->close=[](void* ptr){ delete static_cast<Compiler*>(ptr); };
    c->worker=std::thread(&Compiler::run,c.get());
    return c.release();
}

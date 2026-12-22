#pragma once
#include "shader_compiler.hpp"
#include <string>
#include <vector>

// Shared by offline record publication and the live shader compiler.
namespace petafab::reflection {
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

inline std::string typeName(slang::TypeReflection* type) {
    Slang::ComPtr<slang::IBlob> name;
    if (!type || SLANG_FAILED(type->getFullName(name.writeRef())) || !name) return {};
    return {static_cast<const char*>(name->getBufferPointer()),name->getBufferSize()};
}
// Publish a single element for arrays and the pointee type for pointers.
// Offsets are relative to their container. Never follow a device address.
inline bool describeMember(Layout* t,Member& m,unsigned depth=0,const Path* parent=nullptr) {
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
inline Fields members(Layout* layout) {
    Member root;
    if (!describeMember(layout,root)) return {};
    return std::move(root.children);
}

}

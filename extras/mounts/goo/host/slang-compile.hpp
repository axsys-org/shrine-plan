#pragma once
#include "shader_compiler.hpp"
#include <memory>
#include <mutex>

namespace goo_shader {
// Share the Slang standard library across live pipelines. Modules and
// diagnostics stay local to an individual edit. Never compile on the UI
// or the host mailbox reader, and never wait on another executor job.
struct SDK {
    std::mutex use;
    Slang::ComPtr<slang::IGlobalSession> session;
    static std::shared_ptr<SDK> acquire() {
        static std::mutex init;
        static std::weak_ptr<SDK> cached;
        std::lock_guard lock(init);
        if (auto active=cached.lock()) return active;
        auto next=std::make_shared<SDK>();
        if (SLANG_FAILED(slang::createGlobalSession(next->session.writeRef()))) return {};
        cached=next;
        return next;
    }

#ifdef LIVE_METAL
    static constexpr unsigned count=1;
#else
    static constexpr unsigned count=2;
#endif
    // Caller holds use across every stage of a linked pipeline.
    bool compile(const shader_compiler::Request& req, shader_compiler::Variant (&v)[count]) {
        for (unsigned i=0;i<count;++i) {
#ifdef LIVE_METAL
            bool ok=v[i].compile(session,req,false,SLANG_METAL);
#else
            bool ok=v[i].compile(session,req,i!=0) && shader_compiler::validate(v[i]);
#endif
            if (!ok) { v[i].diagnostics(); return false; }
        }
        return true;
    }
};
}

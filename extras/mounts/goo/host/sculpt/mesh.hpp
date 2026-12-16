#pragma once
#include "../plan.hpp"
#include "../petafab/mesh.h"
#include <string>
#include <unordered_map>

namespace goo_plan {
// Main-thread views borrow an application-owned model. Only the synchronous
// inspector borrows a PLAN value, valid until the next actor request.
struct Mesh {
    virtual ~Mesh() = default;
    virtual std::string send(const std::string& command = {}, unsigned a=0, unsigned b=0, bool query=false) = 0;
    virtual const petafab::MeshView* draw(unsigned width, unsigned height) = 0;
    virtual Value inspect() = 0;
};

class Model;
class Models {
    std::unique_ptr<GooRuntime, decltype(&goo_runtime_close)> runtime{nullptr, goo_runtime_close};
    std::unordered_map<std::string,std::unique_ptr<Model>> models;
    void* device = nullptr;
    petafab::MeshProbe probe = nullptr;
    static unsigned sample(void*, PinSession*, Value);
public:
    const unsigned wake;
    Models();
    ~Models();
    Model& mount(const std::string& binding, const std::string& directory, const std::string& asset);
    void poll();
    void inspect() { if (runtime) goo_runtime_poll(runtime.get()); }
    unsigned inspectionWake() const { return wake + 1; }
    void observe(void* context, petafab::MeshProbe read) { device = context; probe = read; }
    std::string evaluate(const std::string& source);
    void collect() { if (runtime) goo_runtime_collect(runtime.get()); }
    std::unique_ptr<Mesh> attach(const std::string& binding, const std::string& directory, const std::string& asset);
};
}

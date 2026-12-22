#pragma once
#include "shrine/scene_items.hpp"
#include "shrine/curve_path.hpp"
#include "../../goo/host/document.hpp"
#include <chrono>
#include <ctime>
#include <fstream>
#include <unordered_map>
#include <unistd.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

#include "mesh.hpp"

namespace goobase {
using namespace goo_plan;
using goo_plan::Boolean;
using goo_plan::decimal;
using std::vector;
using std::unordered_map;
using goo_scene::Item;
using goo_scene::Rect;
using goo_scene::ScrollPane;

string env(const char *) { return {}; }
uint64_t ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
string digest(const string &input) {
    unsigned char hash[32];
#ifdef __APPLE__
    CC_SHA256(input.data(), input.size(), hash);
#else
    SHA256((const unsigned char *)input.data(), input.size(), hash);
#endif
    return hex(hash, 32);
}
const string &str(const Json &j) { return j.get_ref<const string &>(); }
#include "../../goo/host/borrow.hpp"
#include "../../goo/host/frame.hpp"
#define GOO_BUNDLE_ONLY
#include "../../goo/host/gallery.hpp"
#undef GOO_BUNDLE_ONLY

struct Scene {
    Plan vm{goo_create()};
    std::unique_ptr<Gallery> gallery;
    vector<Item> items, old;
    vector<ScrollPane> panes;
    goo_display::List display;
    Json meta;
    int width=0, height=0;
    bool modal=false;
    string directory, owner, active;
    unordered_map<string,std::shared_ptr<Mesh>> resources;
    // Hold one small immutable bundle bank across page changes. Admission
    // still happens before attach. Never retain editable kernels here.
    std::shared_ptr<Mesh> resident;
    std::function<void(std::shared_ptr<Mesh>)> ready;
    std::function<void(bool)> prepareProgram;

    // File-backed views and mutable kernels share loading and cancellation.
    // Only a mutable binding receives geometry events.
    std::shared_ptr<Mesh> attach(const string &key,const string &asset,bool immutable) {
        string page=gallery->meta.at("page");
        if(owner!=page) resources.clear();
        owner=page;
        auto &slot=resources[key];
        if(slot && slot->asset==asset && slot->immutable==immutable) return slot;
        if(immutable && resident && resident->asset==asset && resident->binding==key)
            return slot=resident;
        auto model=slot=std::make_shared<Mesh>();
        model->binding=key;
        model->asset=asset;
        model->immutable=immutable;
        auto open=[model,path=directory,prepare=prepareProgram] {
            try {
                model->open(path);
                if(prepare) prepare(model->immutable);
            }
            catch(const std::exception &e) {
                fprintf(stderr,"Mesh %s: %s\n",model->binding.c_str(),e.what());
                model->points.clear();
                model->indices.clear();
                model->projection="unavailable";
            }
        };
        if(ready) {
            auto publish=ready;
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
                open();
                dispatch_async(dispatch_get_main_queue(),^{
                    model->loading=false;
                    publish(model);
                });
            });
        } else { open(); model->loading=false; }
        return model;
    }
    string request(const Json &query) {
        active=query.at("binding").get<string>();
        auto slot=attach(active,query.value("asset",""),false);
        if(slot->loading) return "loading";
        slot->send(query);
        return slot->projection;
    }

    bool provide(const string &key,const string &contract,const char *status="active") {
        auto &r=gallery->provision(key,contract);
        if(!r.at("ready").get<bool>()) return false;
        if(r["status"]!=status) {
            r["status"]=status;
            if(r["status"]=="failed") fprintf(stderr,"Unavailable %s: %s\n",contract.c_str(),key.c_str());
        }
        return true;
    }
    void modelStatus(const Mesh &m) {
        if(m.immutable && !m.loading && !m.points.empty() &&
           m.points.size()*sizeof(m.points[0])+m.indices.size()*sizeof(m.indices[0]) <= (4u<<20))
            resident=resources.at(m.binding);
        provide(m.binding,"model",m.loading?"loading":m.points.empty()?"failed":"active");
    }

    void open(const string &dir) {
        resident.reset();
        directory=dir;
        string root = GOO_GALLERY_ROOT;
        unsigned char hash[32], program[32];
        for (unsigned i=0; i<32; ++i)
            hash[i]=std::stoul(root.substr(2*i,2), nullptr, 16);
        std::ifstream file(dir+"/gallery.p6",std::ios::binary | std::ios::ate);
        require(vm && file.tellg()>0,"Missing gallery bundle");
        vector<unsigned char> bytes(file.tellg());
        file.seekg(0);
        require(bool(file.read((char*)bytes.data(),bytes.size())),"Incomplete gallery bundle");
        if (goo_gallery_open(vm.get(),bytes.data(),bytes.size(),hash,program))
            throw std::runtime_error(goo_error(vm.get()));
        gallery=std::make_unique<Gallery>(vm.get(),nullptr);
    }
    void send(const Json &event) {
        old.clear();
        old.swap(items);
        panes.clear();
        Frame frame{items,panes,old.data(),old.size()};
        if(!gallery->mesh) {
            resources.clear();
            gallery->mesh=[this](const Json &query){return request(query);};
            gallery->providers={"/io/execution/local","/io/shaders/precompiled","/io/assets/bundle",
                                "/io/paint/published","/io/backdrop/snapshot","/io/surface/sampled"};
            if(std::ifstream(directory+"/model/vertex.metal") && std::ifstream(directory+"/model/fragment.metal"))
                gallery->providers.push_back("/io/geometry/model/metal");
            if(std::ifstream(directory+"/mesh/vertex.metal") && std::ifstream(directory+"/mesh/fragment.metal"))
                gallery->providers.push_back("/io/geometry/indexed/metal");
        }
        meta=gallery->event(event,frame);
        if(!resources.empty() && str(meta.at("page"))!=owner) resources.clear();
        modal=std::any_of(items.begin(),items.end(),[](const Item &i){return i.modal;});
        compile_display();
    }
    void resize(int w,int h) {
        width=w; height=h;
        send({{"type","viewport"},{"width",w},{"height",h}});
    }
    void compile_display()
    {
        display.begin(width, height, int(items.size()));
        for (int index = 0; index < int(items.size()); ++index)
        {
            Item& i = items[index];
            const bool key = i.boolean_input() || i.kind == "radio";
            const bool target = (i.focusable() || i.observe_hover || i.interaction == "hover") &&
                                foil_input::scope(modal, i.modal, i.interaction == "dismiss");
            const int op = i.paint_op >= 0 ? i.paint_op : int(foil_input::displayOp(i.kind == "image", i.style == "component-check-mark" && i.kind == "group",
                key && i.style == "prepared-choice", key && i.style == "base", i.maximum > 0, i.editable() && !i.otp_cells));
            goo_display::Command* c = display.add(index, goo_display::Op(op), {i.x,i.y,i.w,i.h}, i.clip.value_or(display.viewport),
                                  i.shadow_sigma, target, i.kind == "arc", i.arc_start, i.arc_end, i.border,
                                  false);
            if (!c) continue;
            if(i.style=="model" && !resources.count(i.value)) {
                if(provide(i.value,"model","loading")) modelStatus(*attach(i.value,i.value,true));
            }
            if((i.effect.program && !provide("atlas","paint")) ||
               (i.effect.mode==5 && !provide("atlas","backdrop"))) i.effect={};
            const unsigned brush = i.paint_brush >= 0 ? unsigned(i.paint_brush)
                : unsigned(foil_input::brush(i.shadow_sigma > 0, i.kind == "band", i.kind == "arc", i.end_fill >= 0));
            c->background(i.fill, i.stroke, i.focus_stroke, i.enabled ? i.pressed_fill : -1, i.end_fill, i.fill_opacity,
                          i.band_end_opacity, i.fill_stop, i.radius, i.border, i.shadow_sigma, brush, i.arc_start, i.arc_end, i.band_edges);
        }
    }
};
}

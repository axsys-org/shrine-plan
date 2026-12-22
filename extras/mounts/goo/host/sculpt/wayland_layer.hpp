#pragma once
#ifdef PETAFAB_WAYLAND_LAYER
#include "viewporter.h"
#include <wayland-client.h>
#include <sys/mman.h>
#include <unistd.h>

// SDL keeps its input surface and frame callbacks. Vulkan owns the pixels of
// a desynchronized child so SDL's full-surface damage cannot cover our edits.
struct WaylandLayer {
    wl_compositor* compositor{};
    wl_subcompositor* subs{};
    wl_shm* shm{};
    wp_viewporter* viewporter{};
    wl_surface* parent{};
    wl_surface* surface{};
    wl_subsurface* sub{};
    wp_viewport* viewport{};
    static void bind(void* data, wl_registry* reg, uint32_t id, const char* name, uint32_t version) {
        auto& l = *static_cast<WaylandLayer*>(data);
        if (!strcmp(name,"wl_compositor") && version >= 4)
            l.compositor = static_cast<wl_compositor*>(wl_registry_bind(reg,id,&wl_compositor_interface,4));
        if (!strcmp(name,"wl_subcompositor"))
            l.subs = static_cast<wl_subcompositor*>(wl_registry_bind(reg,id,&wl_subcompositor_interface,1));
        if (!strcmp(name,"wl_shm"))
            l.shm = static_cast<wl_shm*>(wl_registry_bind(reg,id,&wl_shm_interface,1));
        if (!strcmp(name,"wp_viewporter"))
            l.viewporter = static_cast<wp_viewporter*>(wl_registry_bind(reg,id,&wp_viewporter_interface,1));
    }

    bool open(gpu::LinuxWindow& native) {
        if (!native.wayland_surface) return true;
        auto* display = static_cast<wl_display*>(native.display);
        wl_registry* reg = wl_display_get_registry(display);
        static const wl_registry_listener listener{bind, [](void*,wl_registry*,uint32_t){}};
        wl_registry_add_listener(reg,&listener,this);
        const int status = wl_display_roundtrip(display);
        wl_registry_destroy(reg);
        if (status < 0) return false;
        if (!compositor || !subs || !shm || !viewporter) return true;
        parent = static_cast<wl_surface*>(native.wayland_surface);
        surface = wl_compositor_create_surface(compositor);
        sub = wl_subcompositor_get_subsurface(subs,surface,parent);
        wl_subsurface_set_desync(sub);
        viewport = wp_viewporter_get_viewport(viewporter,surface);
        wl_region* region = wl_compositor_create_region(compositor);
        wl_surface_set_input_region(surface,region);
        wl_region_add(region,0,0,INT32_MAX,INT32_MAX);
        wl_surface_set_opaque_region(surface,region);
        wl_region_destroy(region);
        native.wayland_surface = surface;
        return true;
    }

    bool resize(int w, int h, gpu::uint32x2 pixels) {
        if (!surface || w<=0 || h<=0 || !pixels.x || !pixels.y) return true;
        // The parent needs a buffer to be mapped. Sparse, black, never drawn.
        if (pixels.x > INT32_MAX / 4 / pixels.y) return false;
        const int bytes = int(pixels.x * pixels.y * 4);
        const int fd = memfd_create("petafab-parent", MFD_CLOEXEC);
        if (fd < 0) return false;
        wl_shm_pool* pool = ftruncate(fd,bytes) ? nullptr : wl_shm_create_pool(shm,fd,bytes);
        close(fd);
        if (!pool) return false;
        wl_buffer* buffer = wl_shm_pool_create_buffer(pool,0,pixels.x,pixels.y,pixels.x*4,WL_SHM_FORMAT_XRGB8888);
        wl_shm_pool_destroy(pool);
        wp_viewport_set_destination(viewport,w,h);
        wl_surface_attach(parent,buffer,0,0);
        wl_surface_damage(parent,0,0,w,h);
        wl_surface_commit(parent);
        wl_buffer_destroy(buffer);
        return true;
    }

    ~WaylandLayer() {
        if (viewport) wp_viewport_destroy(viewport);
        if (sub) wl_subsurface_destroy(sub);
        if (surface) wl_surface_destroy(surface);
        if (viewporter) wp_viewporter_destroy(viewporter);
        if (shm) wl_shm_destroy(shm);
        if (subs) wl_subcompositor_destroy(subs);
        if (compositor) wl_compositor_destroy(compositor);
    }
};
#else
struct WaylandLayer {
    bool open(gpu::LinuxWindow&) { return true; }
    bool resize(int, int, gpu::uint32x2) { return true; }
};
#endif

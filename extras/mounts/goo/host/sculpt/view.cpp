#include "editor.hpp"
#include "shader_code.hpp"
#include "sdl3_linux.hpp"
#include <NoGraphicsAPIUtility/bump_allocator.hpp>
#include <deque>
#include <cstring>
#include "wayland_layer.hpp"
#include "model.hpp"
#ifdef PETAFAB_SCULPT_LIVE
#include "../peer.hpp"
#elif defined(PETAFAB_NATIVE_PROFILER)
#include "monitor.hpp"
#endif

static SDL_SharedObject* traceLibrary;

struct Editor : TerrainEditor {
    std::vector<float4> normals;
    bool orbit = false;
    float pitch = 0;
    bool viewing() const { return !normals.empty(); }
    bool set_view(Value reply) {
        Value pose = goo_at(reply,0);
        if (goo_count(pose)!=3) return false;
        constexpr float radians = 3.14159265f/1800;
        angle = float(goo_at(pose,0))*radians;
        pitch = float(goo_at(pose,1))*radians;
        zoom = float(goo_at(pose,2))*.001f;
        return true;
    }

    bool open(const char* path=nullptr) {
        if (path) {
            Value reply = model::send(vm, 0,0,0,path);
            if (set_view(reply) && model::unpack(reply,vertices,indices,normals)) return true;
            fprintf(stderr,"Could not load binary STL %s. %s\n",path,goo_error(vm));
            return false;
        }
        return mount(SDL_RegisterEvents(1));
    }
    void camera(int w, int h) {
        float aspect = float(w)/h;
        if (viewing()) {
            const float extent = zoom*fmaxf(1.f,.8f/aspect);
            matrix = math::ortho_rh_zo(-extent*aspect,extent*aspect,extent,-extent,.1f,6.f)
                   * math::translation({0,0,-2}) * math::rotation_x(pitch) * math::rotation_y(angle);
            return;
        }
        TerrainEditor::camera(w,h);
    }

    // The view stays fixed during a vertical stroke. Bound the entire swept
    // triangle fan once, including the old position and both height limits.
    Scissor stroke_bounds(uint32x2 size) const {
        float l = size.x, t = size.y, r = 0, b = 0;
        auto include = [&](float4 p) {
            const float4 clip = matrix * p;
            const float x = (clip.x+1)*size.x*.5f, y = (clip.y+1)*size.y*.5f;
            l = fminf(l,x); t = fminf(t,y);
            r = fmaxf(r,x); b = fmaxf(b,y);
        };
        // The regular grid and orthographic projection make the eight
        // corners conservative for the disk and its incident triangles.
        const int center = int(active % gridSide), z = int(active / gridSide);
        const int extent = int(radius) + 1;
        for (int i : {center-extent, center+extent})
            for (int j : {z-extent, z+extent}) {
                const int col = SDL_clamp(i, 0, int(gridSide)-1);
                const int row = SDL_clamp(j, 0, int(gridSide)-1);
                float4 point = vertices[row*gridSide+col];
                point.y = 0; include(point);
                point.y = maxHeight; include(point);
            }
        const int x = int(fmaxf(0,floorf(l)-2)), y = int(fmaxf(0,floorf(t)-2));
        return {.x=x, .y=y, .width=uint32(fminf(size.x,ceilf(r)+2)-x), .height=uint32(fminf(size.y,ceilf(b)+2)-y)};
    }

    // Keep occluders and terrain revealed by lowering the picked vertex.
    // Reject only triangles with all corners beyond the same edge.
    uint32 stroke_indices(uint32x2 size, GpuCpuRange<uint32> dst) const {
        std::vector<uint8> outside(vertices.size());
        const float l = damage.x-1.f, r = damage.x+damage.width+1.f;
        const float t = damage.y-1.f, b = damage.y+damage.height+1.f;
        for (uint32 i = 0; i < vertices.size(); ++i) {
            const float4 p = matrix * vertices[i];
            const float x = (p.x+1)*size.x*.5f, y = (p.y+1)*size.y*.5f;
            outside[i] = (x<l) | ((x>r)<<1) | ((y<t)<<2) | ((y>b)<<3);
        }
        outside[active] = 0;
        std::vector<uint32> selected;
        selected.reserve(dst.size/sizeof(uint32));
        for (size_t i = 0; i < indices.size(); i += 3) {
            const uint32* face = indices.data()+i;
            if (outside[face[0]] & outside[face[1]] & outside[face[2]]) continue;
            if (selected.size()+3 > dst.size/sizeof(uint32)) return 0;
            selected.insert(selected.end(),face,face+3);
        }
        if (!selected.empty()) memcpy(dst.cpu,selected.data(),selected.size()*sizeof(uint32));
        return uint32(selected.size());
    }

    bool input(const SDL_Event& e, int w, int h, bool& redraw) {
        switch (e.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (active != none || orbit) break;
            if (e.button.button == SDL_BUTTON_RIGHT) orbit = true;
            if (e.button.button == SDL_BUTTON_LEFT && viewing()) orbit = true;
            else if (e.button.button == SDL_BUTTON_LEFT) {
                if (!pick(e.button.x, e.button.y, w, h)) return false;
                redraw |= active != none;
            }
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (orbit) {
                redraw = true;
                if (viewing()) return set_view(model::send(vm, 1,lroundf(e.motion.xrel),lroundf(e.motion.yrel)));
                return move(Orbit, e.motion.xrel);
            } else if (active != none) {
                redraw = true;
                return change(Preview, e.motion.y, h);
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button == SDL_BUTTON_RIGHT || (viewing() && e.button.button == SDL_BUTTON_LEFT)) orbit = false;
            if (e.button.button == SDL_BUTTON_LEFT && active != none) {
                redraw = true;
                return change(Commit, e.button.y, h);
            }
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (active == none) {
                redraw = true;
                if (viewing()) return set_view(model::send(vm, 2,lroundf(-1000*e.wheel.y)));
                return move(Zoom, -e.wheel.y);
            }
            break;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.repeat) break;
            if (viewing()) {
                if (e.key.key != SDLK_HOME && e.key.key != SDLK_ESCAPE) break;
                redraw = true;
                orbit = false;
                return set_view(model::send(vm, 3));
            }
            if (active == none && (e.key.key == SDLK_LEFTBRACKET || e.key.key == SDLK_RIGHTBRACKET || e.key.key == SDLK_0)) {
                if (e.key.key == SDLK_0) radius = 0;
                else if (e.key.key == SDLK_LEFTBRACKET) radius = radius <= 2 ? 0 : radius / 2;
                else radius = radius ? SDL_min(64u, 2*radius) : 2;
                if (SDL_Window* window = SDL_GetWindowFromID(e.key.windowID)) {
                    char title[96];
                    SDL_snprintf(title, sizeof title, "Petafab | Sculpt | Brush radius %u cells   [ ]   0 point", radius);
                    SDL_SetWindowTitle(window, title);
                }
                break;
            }
            if (e.key.key == SDLK_1 || e.key.key == SDLK_2) {
                damage.width = 0;
                redraw = true;
                return transition(Material, e.key.key == SDLK_2);
            }
            if (e.key.key == SDLK_Z && (e.key.mod & SDL_KMOD_CTRL) && active == none) {
                redraw = true;
                return change(Undo, 0, h);
            }
            if (e.key.key != SDLK_ESCAPE) break;
            [[fallthrough]];
        case SDL_EVENT_WINDOW_FOCUS_LOST:
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            if (active != none && !transition(Cancel)) return false;
            orbit = false;
            [[fallthrough]];
        case SDL_EVENT_WINDOW_EXPOSED:
            damage.width = 0;
            redraw = true;
            break;
        }
        return true;
    }
};

struct Renderer {
    Device* device;
    LinuxWindow& native;
    using PresentTrace = void (*)(void*, void*, uint64_t);
    PresentTrace feedback = nullptr;
    PSO* pso = nullptr;
    GpuHeap storage{};
    GpuCpuRange<float4> positions{};
    GpuCpuRange<uint32> indices{};
    GpuCpuRange<uint32> stroke{};
    uint32 strokeCount = none;
    uint64 strokeFrames = 0;
    GpuCpuRange<Terrain> roots[2]{};
    CommandPool* pools[2]{};
    uint64 stamps[2][2]{};
    TimelinePoint last{};
    TextureHeap depth_memory{};
    Texture* depth = nullptr;
    RenderView* depth_view = nullptr;
    uint32x2 extent{};

    bool init(const Editor& scene) {
        if (const char* path = getenv("PETAFAB_PRESENT_LIBRARY"); path && native.wayland_surface) {
            traceLibrary = SDL_LoadObject(path);
            if (!traceLibrary || !(feedback = reinterpret_cast<PresentTrace>(SDL_LoadFunction(traceLibrary, "petafab_trace_present"))))
                return false;
            feedback(native.display, native.wayland_surface, 0);
        }
        const auto vs = read_shader(scene.viewing() ? SHADERS "stl.vert" : SHADERS "terrain.vert");
        const auto fs = read_shader(scene.viewing() ? SHADERS "stl.frag" : SHADERS "terrain.frag");
        if (vs.data && fs.data) {
            pso = create_graphics_pso(device, {
                .vertex = {.code = {vs.data, vs.size}, .entry_point = "vertexMain"},
                .fragment = {.code = {fs.data, fs.size}, .entry_point = "fragmentMain"},
                .color_targets = {{.format = Format::bgra8_srgb}}, .depth_format = Format::d32_float});
        }
        free(vs.data);
        free(fs.data);
        if (!pso) return false;
        const size_t vb = scene.vertices.size()*sizeof(float4), nb = scene.normals.size()*sizeof(float4), ib = scene.indices.size()*sizeof(uint32);
        // A wide stroke can always fall back to the complete index bank.
        constexpr size_t scratch = 64 * 1024;
        storage = create_gpu_heap(device, vb + nb + ib + scratch + 1024);
        if (!storage.owner) return false;
        BumpAllocator data(storage.range, get_device_caps(device).root_alignment);
        positions = data.allocate<float4>(scene.vertices.size()+scene.normals.size());
        indices = data.allocate<uint32>(scene.indices.size());
        stroke = data.allocate<uint32>(scratch/sizeof(uint32));
        if (!positions.cpu || !indices.cpu || !stroke.cpu) return false;
        memcpy(positions.cpu, scene.vertices.data(), vb);
        if (nb) memcpy(positions.cpu+scene.vertices.size(),scene.normals.data(),nb);
        memcpy(indices.cpu, scene.indices.data(), ib);
        last.semaphore = create_timeline_semaphore(device);
        for (unsigned i=0; i<2; ++i) {
            roots[i] = data.allocate_root<Terrain>();
            pools[i] = create_command_pool(device);
            if (!roots[i].cpu || !pools[i]) return false;
        }
        fprintf(stderr, "sculpt %s vertices=%zu triangles=%zu upload=%zu+%zu\n",
                get_device_caps(device).device_name, scene.vertices.size(), scene.indices.size()/3, vb+nb, ib);
        return last.semaphore != nullptr;
    }

    void release_depth() {
        destroy_render_view(depth_view);
        destroy_texture(depth);
        destroy_texture_heap(depth_memory);
    }

    // A completed stamp already has its exact pixels on screen. Retire the
    // last reader and update the shared bank without presenting them twice.
    size_t upload(Editor& scene) {
        const size_t writes = scene.edits.size();
        if (!writes) return 0;
        if (last.value) wait_timeline(last);
        for (uint32 id : scene.edits) positions.cpu[id] = scene.vertices[id];
#ifdef PETAFAB_SCULPT_LIVE
        if (scene.profile) scene.profile->positions(sizeof(float4));
#elif defined(PETAFAB_NATIVE_PROFILER)
        if (scene.recorder.enabled && !scene.recorder.call("positions")) scene.recorder.enabled=false;
#endif
        scene.edits.clear();
        return writes;
    }

    bool draw(Editor& scene, bool& redraw) {
        const uint64_t begin = trace ? now_ns() : 0;
        const uint32 slot = last.value % 2;
        const size_t writes = upload(scene);
        if (!writes && last.value >= 2) {
            wait_timeline({last.semaphore, last.value-1});
        }
        const uint64_t slotReady = trace ? now_ns() : 0;
        // Reuse the normal slot fence. No extra wait for profiling.
        if (trace && last.value >= 2) {
            read_timestamps(pools[slot]);
            if (stamps[slot][1] > stamps[slot][0])
                fprintf(stderr, "gpu seq=%llu ns=%.0f\n", (unsigned long long)(last.value-1),
                        double(stamps[slot][1]-stamps[slot][0]) * get_device_caps(device).timestamp_period_ns);
        }
        reset_command_pool(pools[slot]);
        CommandBuffer* cmd = begin_commands(pools[slot]);
        const SwapchainFrame frame = acquire(cmd);
        const uint64_t acquired = trace ? now_ns() : 0;
        if (!frame.render_view) {
            SDL_Delay(4);
            return true;
        }
        scene.camera(frame.extent.x, frame.extent.y);
        if (frame.extent.x != extent.x || frame.extent.y != extent.y) {
            if (depth) wait_timeline(last);
            release_depth();
            depth = nullptr;
            depth_view = nullptr;
            extent = frame.extent;
            scene.damage.width = 0;
            if (trace) fprintf(stderr, "extent width=%u height=%u\n", extent.x, extent.y);
            TextureDesc desc{.extent = {extent.x, extent.y, 1}, .format = Format::d32_float, .usage = TextureUsage::depth_stencil_attachment};
            depth_memory = create_texture_heap(device, get_texture_size_align(device, desc).size);
            if (!depth_memory.owner || !(depth = create_texture(device, desc, depth_memory, 0))) return false;
            initialize_texture(cmd, depth);
            depth_view = create_render_view(depth);
            if (!depth_view) return false;
        }
        const bool partial = scene.active != none && scene.damage.width && !writes;
        // Only reuse an image rendered since this stroke's first full frame.
        // The normal slot wait has retired all earlier readers of the scratch bank.
        strokeFrames = partial ? strokeFrames + 1 : 0;
        const bool local = frame.age && frame.age <= strokeFrames;
        if (!partial) strokeCount = none;
        const bool prepare = local && strokeCount == none;
        if (prepare) strokeCount = scene.stroke_indices(extent, stroke);
#ifdef PETAFAB_SCULPT_LIVE
        if (prepare && scene.profile) scene.profile->scratch(strokeCount*sizeof(uint32));
#elif defined(PETAFAB_NATIVE_PROFILER)
        if (prepare && scene.recorder.enabled && !scene.recorder.call("scratch","",strokeCount*sizeof(uint32))) return false;
#endif
        const bool subset = local && strokeCount;
        *roots[slot].cpu = scene.pose(positions.gpu, scene.viewing() ? uint32(scene.normals.size()) : scene.material);
        if (trace) write_timestamp(cmd, &stamps[slot][0]);
        barrier(cmd, Stage::depth_stencil_tests, Access::depth_stencil_write, Stage::depth_stencil_tests, Access::depth_stencil_write);
        begin_render_pass(cmd, {
            .colors = {{.render_view=frame.render_view, .load=LoadOp::clear, .clear={.007f,.009f,.025f,1}}},
            .depth = {.render_view=depth_view, .load=LoadOp::clear, .store=StoreOp::discard},
            .render_area = local ? &scene.damage : nullptr});
        set_depth_stencil(cmd, {.depth_test=true, .depth_write=true});
        bind_pso(cmd, pso);
        draw_indexed(cmd, roots[slot].gpu, gpu_range(subset ? stroke : indices), IndexType::uint32,
                     subset ? strokeCount : uint32(scene.indices.size()));
        end_render_pass(cmd);
        if (trace) write_timestamp(cmd, &stamps[slot][1]);
        end_commands(cmd);
        ++last.value;
        if (feedback) feedback(native.display, native.wayland_surface, last.value);
        const uint64_t submit = trace ? now_ns() : 0;
        submit_and_present(device, {.commands={cmd}, .completion=last, .present_damage=partial ? &scene.damage : nullptr});
        redraw = false;
        if (trace) fprintf(stderr,"frame=%llu positions=%zu indices=%zu root=%zu begin=%llu slot=%llu acquired=%llu submit=%llu sent=%llu local=%d count=%u\n",
                           (unsigned long long)last.value, writes*sizeof(float4), prepare ? strokeCount*sizeof(uint32) : 0, sizeof(Terrain),
                           (unsigned long long)begin, (unsigned long long)slotReady, (unsigned long long)acquired,
                           (unsigned long long)submit, (unsigned long long)now_ns(), local, subset ? strokeCount : uint32(scene.indices.size()));
        if (scene.active != none && !partial && !scene.pending()) scene.damage = scene.stroke_bounds(extent);
        return true;
    }

    ~Renderer() {
        wait_idle(device);
        release_depth();
        for (auto* pool : pools) destroy_command_pool(pool);
        destroy_timeline_semaphore(last.semaphore);
        destroy_pso(pso);
        destroy_gpu_heap(storage);
    }
};

#ifdef PETAFAB_NATIVE_PROFILER
#include "bench.hpp"
#endif

static bool run(SDL_Window* window, LinuxWindow& native, Device* device, WaylandLayer& layer, const char* path) {
    Editor scene;
    Renderer renderer{device, native};
    if (!scene.open(path) || !renderer.init(scene)) return false;
#ifdef PETAFAB_SCULPT_LIVE
    std::unique_ptr<goo_plan::Peer> peer;
    if (const char *url = getenv("PETAFAB_LIVE"); !path && url && *url) {
        const Uint32 wake = SDL_RegisterEvents(1);
        if (!wake) return false;
        try {
            peer = std::make_unique<goo_plan::Peer>(scene.vm, url, "sculpt/program", goo_plan::hex(hash, 32), wake, scene.profile.get());
        } catch (const std::exception& e) {
            fprintf(stderr, "Pairing sculpt: %s\n", e.what());
            return false;
        }
    }
#endif
#ifdef PETAFAB_NATIVE_PROFILER
    inspector::Window monitor(device,scene.recorder);
    if (path || !monitor.open(scene.vm)) return false;
#endif
    bool redraw = true, resized = true;
    int w, h;
    if (!SDL_GetWindowSize(window, &w, &h)) return false;
    // Coalesce motion, preserving button/key boundaries and inspection
    // order. At capacity leave further input in SDL until the stamp retires.
    constexpr size_t limit = 64;
    std::deque<SDL_Event> deferred;
    SDL_Event event;
    bool replay = false;
    auto next = [&] {
        replay = !scene.pending() && !deferred.empty();
        if (replay) {
            event = deferred.front();
            deferred.pop_front();
            return true;
        }
        return SDL_PollEvent(&event);
    };
    for (;;) {
        if (deferred.size() == limit) scene.phase.wait(Editor::Phase::Working);
        if (scene.phase.load() == Editor::Phase::Ready) {
            const auto begin = trace ? now_ns() : 0;
            if (!scene.finish()) return false;
            const size_t writes = renderer.upload(scene);
            if (trace) fprintf(stderr, "settled input=%llu begin=%llu positions=%zu end=%llu deferred=%zu\n",
                (unsigned long long)scene.released, (unsigned long long)begin, writes*sizeof(float4),
                (unsigned long long)now_ns(), deferred.size());
        }
        replay = false;
        bool received;
        if (redraw || (!scene.pending() && !deferred.empty())) received = next();
#ifdef PETAFAB_NATIVE_PROFILER
        else if (monitor.drawable()) received = SDL_WaitEventTimeout(&event, monitor.timeout());
#endif
        else if (scene.pending()) received = SDL_WaitEventTimeout(&event, 32);
        else if (!(received = SDL_WaitEvent(&event))) return false;
        while (received) {
            if (event.type == SDL_EVENT_QUIT) return true;
#ifdef PETAFAB_NATIVE_PROFILER
            if (SDL_GetWindowFromEvent(&event)==monitor.window.get()) {
                if (scene.recorder.enabled && !monitor.input(event)) return false;
                received = next();
                continue;
            }
            if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return true;
#endif
            if (!replay && event.type == SDL_EVENT_WINDOW_RESIZED) {
                w = event.window.data1;
                h = event.window.data2;
                resized = true;
            }
            if (!replay && event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
                native.extent = {uint32(event.window.data1), uint32(event.window.data2)};
                resized = true;
            }
            if (scene.pending()) {
                switch (event.type) {
                case SDL_EVENT_WINDOW_EXPOSED:
                    redraw = true;
                    break;
                case SDL_EVENT_WINDOW_RESIZED:
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                    redraw = true;
                    if (deferred.empty()) break;
                    [[fallthrough]];
                case SDL_EVENT_WINDOW_FOCUS_LOST:
                case SDL_EVENT_KEY_DOWN:
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                case SDL_EVENT_MOUSE_BUTTON_UP:
                case SDL_EVENT_MOUSE_WHEEL:
                    deferred.push_back(event);
                    break;
                case SDL_EVENT_MOUSE_MOTION:
                    if (!deferred.empty() && deferred.back().type == event.type) {
                        event.motion.xrel += deferred.back().motion.xrel;
                        event.motion.yrel += deferred.back().motion.yrel;
                        deferred.pop_back();
                    }
                    deferred.push_back(event);
                    break;
                default:
                    if (event.type >= SDL_EVENT_USER && event.type != scene.wake) deferred.push_back(event);
                }
                if (deferred.size() == limit || scene.phase.load() == Editor::Phase::Ready) break;
                received = next();
                continue;
            }
#ifdef PETAFAB_SCULPT_LIVE
            if (peer && event.type == peer->wake) {
                using namespace goo_plan;
                peer->take([&](const Json &request, const Json &) -> Json {
                    if (request.at("method") != "describe") return {{"status", 403}};
                    const Value reply = step(scene.vm, Inspect);
                    if (!reply) return {{"status", 500}};
                    return {{"session", peer->session}, {"entry", peer->entry}, {"pin", peer->pin},
                            {"width", w}, {"height", h}, {"revision", goo_at(reply, 5)}, {"controls", Json::array()},
                            {"dependencies", project(goo_at(goo_at(reply, 6), 0))}};
                });
            }
#endif
            if (!scene.input(event, w, h, redraw)) return false;
            // Submit the release pose before draining another input burst.
            if (scene.pending()) break;
            received = next();
        }
        if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)) redraw = false;
        if (redraw && resized) {
            if (!layer.resize(w,h,native.extent)) return false;
            resized = false;
        }
        if (redraw && !renderer.draw(scene, redraw)) return false;
#ifdef PETAFAB_NATIVE_PROFILER
        if (monitor.drawable() && !monitor.timeout() && !monitor.draw()) return false;
        if (getenv("PETAFAB_PROFILER_BENCH")) return inspector::benchmark(scene,renderer,monitor);
#endif
    }
}

int main(int argc, char** argv) {
    set_error_callback([](const char *message, bool) noexcept { fprintf(stderr, "Sculpt GPU: %s\n", message); });
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    const char* path = nullptr;
    for (int i=1; i<argc; ++i) {
        if (!strcmp(argv[i],"--fullscreen")) flags |= SDL_WINDOW_FULLSCREEN;
        else if (!path) path = argv[i];
        else return 1;
    }
    SDL_Window* window = SDL_CreateWindow(path ? "Petafab | STL" : "Petafab | Sculpt | Point   [ ] brush radius",960,640,flags);
    LinuxWindow native{};
    const char* mode = getenv("PETAFAB_PRESENT_MODE");
    bool ok = false;
    if (window && init_linux_window(native,window)) {
        WaylandLayer layer;
        const bool mailbox = native.wayland_surface && (!mode || !strcmp(mode,"mailbox"));
        Device* device = layer.open(native)
            ? create_device({.window=&native,.swapchain_format=Format::bgra8_srgb,.vsync=!mailbox}).device : nullptr;
        ok = device && run(window, native, device, layer,path);
        if (device) destroy_device(device);
    }
    if (!ok) fprintf(stderr, "Could not run the mesh editor. %s\n", SDL_GetError());
    SDL_DestroyWindow(window);
    SDL_Quit();
    if (traceLibrary) SDL_UnloadObject(traceLibrary);
    return ok ? 0 : 1;
}

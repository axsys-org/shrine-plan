// Test driver for the same in-process Foil window ABI used by the renderer.
// Timing ends before printing diagnostics. No application state lives here.
#include "scene_items.hpp"
#include <SDL3/SDL.h>
#include <chrono>
#include <iostream>

using namespace goo_scene;
using Clock = std::chrono::steady_clock;
extern "C" void *goo_window_open(int, size_t, size_t, Uint32);
extern "C" bool goo_window_step(void *, const Json *, Json *, std::vector<Item> *, std::vector<ScrollPane> *, Item *, size_t);
extern "C" void goo_window_close(void *);
extern "C" Uint32 goo_window_wake(void *);

int main() {
    if (!SDL_Init(SDL_INIT_EVENTS)) return 1;
    const auto start = Clock::now();
    auto window = goo_window_open(NLOHMANN_JSON_VERSION_MAJOR * 10000 + NLOHMANN_JSON_VERSION_MINOR * 100 +
                                  NLOHMANN_JSON_VERSION_PATCH, sizeof(Json), sizeof(Item), 0);
    if (!window) return 1;
    std::vector<Item> items;
    std::vector<ScrollPane> panes;
    Json event, out;
    bool first = true;
    bool ok = true;
    for (std::string line; std::getline(std::cin, line);) {
        event = Json::parse(line);
        items.clear();
        panes.clear();
        auto begin = first ? start : Clock::now();
        ok = goo_window_step(window, &event, &out, &items, &panes, nullptr, 0);
        // The line protocol reports settled frames. Drive the same completion
        // path as SDL and include all I/O in the externally observed time.
        auto deadline = Clock::now() + std::chrono::seconds(95);
        while (event.value("settle", true) && ok && out.value("pending", false)) {
            SDL_Event wake;
            if (Clock::now() >= deadline || !SDL_WaitEventTimeout(&wake, 95000)) return 1;
            if (wake.type != goo_window_wake(window)) continue;
            items.clear();
            panes.clear();
            Json ready = {{"type", "ready"}};
            ok = goo_window_step(window, &ready, &out, &items, &panes, nullptr, 0);
        }
        if (!ok) break;
        out["shownItems"] = items.size();
        out["windowNs"] = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count();
        first = false;
        out["panes"] = Json::array();
        for (auto &p : panes)
            out["panes"].push_back({{"id",p.id}, {"w",p.rect.w}, {"h",p.rect.h}, {"offset",p.offset}});
        std::cout << out << std::endl;
    }
    goo_window_close(window);
    SDL_Quit();
    return ok ? 0 : 1;
}

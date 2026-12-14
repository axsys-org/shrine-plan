// Exercise the prepared renderer through its normal window ABI, with a fixed display scale.
#include "scene_items.hpp"

using namespace goo_scene;

extern "C" void *goo_window_open(int, size_t json, size_t item, Uint32) {
    return json == sizeof(Json) && item == sizeof(Item) ? new unsigned(0) : nullptr;
}

extern "C" void goo_window_close(void *window) { delete static_cast<unsigned *>(window); }

extern "C" bool goo_window_step(void *window, const Json *event, Json *body, std::vector<Item> *items,
                                std::vector<ScrollPane> *, Item *, size_t) {
    unsigned &tick = *static_cast<unsigned *>(window);
    if (event->at("type") == "tick" && ++tick == 130) {
        SDL_Event quit{.type = SDL_EVENT_QUIT};
        if (!SDL_PushEvent(&quit)) return false;
    }
    *body = {{"background", "#ffffff"}, {"tick", tick < 130}};
    Item &text = items->emplace_back();
    text.id = "atlas";
    text.kind = "text";
    text.font = "goo-Mono400";
    text.w = 1800;
    text.h = 450;
    text.ink = 0;
    text.fill = text.stroke = -1;
    // Cold fill, exact repeat, then enough distinct sizes to recycle all 25 pages.
    text.size = tick < 2 ? 128 : 32 + tick % 100;
    text.lines.push_back({"ABCDEFGHIJKLM", 0, 130, -1, {}});
    if (tick < 2) {
        text.lines.push_back({"NOPQRSTUVWXYZabcdefghijk", 0, 270, -1, {}});
        text.lines.push_back({"lmnopqrstuvwxyz0123456789", 0, 410, -1, {}});
    }
    return true;
}

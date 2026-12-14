// Native consumer of geometry/spark. All PLAN reads finish before the first draw.
#include "scene_items.hpp"
#include "curve_path.hpp"
#include "spark.h"

using namespace goo_scene;
using Value = uint64_t;
extern "C" {
int pin_open(const unsigned char*, size_t, const unsigned char*);
void pin_close();
Value goo_entry(), goo_unpin(Value), goo_at(Value, unsigned);
unsigned goo_count(Value), goo_tag(Value);
size_t goo_text(Value, char*);
const unsigned char* pl_pin_hash(Value);
}

struct Spark {
    SceneOutline icon;
    std::vector<float> scales;
    std::string glyph;
    float w = 0, h = 0;

    bool load(Value scene) {
        const Value root = goo_at(scene, 0), shape = goo_unpin(root);
        const Value units = goo_at(shape, 1), points = goo_unpin(goo_at(shape, 2));
        const Value topology = goo_unpin(goo_at(shape, 3)), contours = goo_at(topology, 0);
        if (!units || goo_tag(topology) != 1 || !goo_count(contours)) return false;
        // geometry/make checked connectivity. This adapter takes a unit-square outline.
        auto point = [&](unsigned index) {
            const Value p = goo_at(points, index);
            auto coord = [&](unsigned axis) {
                const Value z = goo_at(goo_at(p, axis), 0);
                return (z & 1 ? -float(z / 2 + 1) : float(z / 2)) / units;
            };
            return float2{coord(0), coord(1)};
        };
        for (unsigned i = 0; i < goo_count(contours); ++i) {
            const Value contour = goo_at(contours, i), edges = goo_at(contour, 1);
            float2 pen = point(goo_at(contour, 0));
            for (unsigned j = 0; j < goo_count(edges); ++j) {
                const Value edge = goo_at(edges, j), control = goo_at(edge, 0);
                const float2 end = point(goo_at(edge, 1));
                if (!icon.path.add(pen, control ? point(goo_at(control, 0)) : end, end)) return false;
                pen = end;
            }
        }
        glyph.resize(goo_text(goo_at(scene, 1), nullptr));
        goo_text(goo_at(scene, 1), glyph.data());
        const Value samples = goo_at(scene, 3);
        for (unsigned i = 0; i < goo_count(samples); ++i)
            scales.push_back(goo_at(samples, i) * 1e-6f);
        icon.scales = scales.data();
        icon.samples = scales.size();
        icon.hz = goo_at(scene, 2);
        if (getenv("PETAFAB_PATH_TRACE")) {
            fprintf(stderr, "geometry pin=");
            const auto* key = pl_pin_hash(root);
            for (unsigned i = 0; i < 32; ++i) fprintf(stderr, "%02x", key[i]);
            fprintf(stderr, " edges=%u samples=%u hz=%u\n", icon.path.count, icon.samples, icon.hz);
        }
        return icon.path.count && icon.samples && icon.hz && !glyph.empty();
    }
};

extern "C" void* goo_window_open(int, size_t json_size, size_t item_size, Uint32) {
    if (json_size != sizeof(Json) || item_size != sizeof(Item)) return nullptr;
    auto scene = std::make_unique<Spark>();
    const bool ok = !pin_open(bundle, sizeof(bundle), hash) && scene->load(goo_at(goo_entry(), 0));
    pin_close();
    return ok ? scene.release() : nullptr;
}

extern "C" void goo_window_close(void* handle) { delete static_cast<Spark*>(handle); }

extern "C" bool goo_window_step(void* handle, const Json* event, Json* body, std::vector<Item>* items,
                                std::vector<ScrollPane>*, Item*, size_t) {
    auto& s = *static_cast<Spark*>(handle);
    if (event->at("type") == "viewport") {
        s.w = event->at("width");
        s.h = event->at("height");
    }
    *body = {{"background", "#101321"}};
    const float em = std::min(.54f * s.h, .38f * s.w);
    Item& item = items->emplace_back();
    item.w = 1.90f * em;
    item.h = em;
    item.x = (s.w - item.w) * .5f;
    item.y = (s.h - em) * .5f;
    item.fill = item.stroke = -1;
    s.icon.ink = 0x66f2c1;
    item.outline = &s.icon;
    item.ink = 0xfff5e5;
    item.font = "goo-Mono400";
    item.shaped_text = true;
    item.size = 1.23f * em;
    item.lines.push_back({s.glyph, item.x + 1.21f * em, item.y + .70f * em, -1, {}});
    return true;
}

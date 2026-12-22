// Items and panes belong to the renderer. Only tracing asks for a document.
float coord(const Json &j, const char *key, bool required = true) {
    float f;
    require(goo_scene::number(j, key, f, 0, required), "Invalid scene coordinate");
    return f;
}
int pigment(const auto &j, const char *key, int fallback = -1) {
    int color = fallback;
    require(goo_scene::color(j, key, color, fallback), "Invalid paint");
    return color;
}
void move_item(Item &i, float dx, float dy, float dw = 0) {
    if (!dx && !dy && !dw) return;
    i.x += dx;
    i.y += dy;
    if (i.clip) {
        i.clip->x += dx;
        i.clip->y += dy;
    }
    for (auto &line : i.lines) {
        line.x += emitted::goo_label_shift(dx, dw, i.text_end);
        line.baseline += dy;
    }
}
struct Frame {
    vector<Item> &items;
    vector<ScrollPane> &panes;
    Item *old = nullptr;
    size_t count = 0;
    Json trace(Json out) const {
        auto box = [](Rect r) -> Json { return {{"x", r.x}, {"y", r.y}, {"w", r.w}, {"h", r.h}}; };
        auto &nodes = out["items"] = Json::array();
        for (const Item &i : items) {
            auto obj = box({i.x, i.y, i.w, i.h});
            obj.update({{"kind", i.kind},
                        {"id", i.id},
                        {"label", i.label},
                        {"value", i.sensitive ? "" : i.value},
                        {"action", i.action},
                        {"enabled", i.enabled},
                        {"pane", i.pane},
                        {"font", i.font},
                        {"size", i.size},
                        {"interaction", i.interaction},
                        {"maximum", i.maximum},
                        {"lines", Json::array()}});
            if (i.clip) obj["clip"] = box(*i.clip);
            if (!i.sensitive)
                for (auto &l : i.lines)
                    obj["lines"].push_back(
                        {{"text", l.text}, {"x", l.x}, {"baseline", l.baseline}, {"width", l.width}});
            nodes.push_back(std::move(obj));
        }
        out["scrollPanes"] = Json::array();
        for (const auto &p : panes) {
            auto obj = box(p.rect);
            obj.update({{"id", p.id}, {"offset", p.offset}, {"maxOffset", p.maximum}, {"lineStep", p.step}});
            out["scrollPanes"].push_back(std::move(obj));
        }
        return out;
    }
};

// The reducer supplies byte gaps and paint order. While dragging inside
// the reader, only the highlights change. Commit at an edge or release.
struct Reader {
    struct Span {
        string before;
        vector<unsigned> bytes;
        vector<float> stops;
        int end;
        float at(unsigned byte) const {
            auto p = std::lower_bound(bytes.begin(), bytes.end(), byte);
            return p == bytes.end() ? stops.back() : stops.at(p - bytes.begin());
        }
    };
    struct Row {
        int x, y, w, h, begin;
        bool lock;
        vector<Span> spans;
    };
    struct Hit {
        unsigned byte;
        int cell;
        bool lock;
    };
    int offset, fill;
    vector<Row> rows;
    explicit Reader(Borrow j) : offset(j["offset"].get<int>()), fill(pigment(j, "fill")) {
        for (auto r : j["rows"]) {
            auto &row = rows.emplace_back(Row{r["x"].get<int>(),
                                              r["top"].get<int>(),
                                              r["w"].get<int>(),
                                              r["height"].get<int>(),
                                              r["begin"].get<int>(),
                                              r["lock"].get<int>() != 0,
                                              {}});
            for (auto s : r["spans"]) {
                auto &span = row.spans.emplace_back(Span{s["before"].get<string>(), s["bytes"].get<vector<unsigned>>(),
                                                         s["stops"].get<vector<float>>(), s["endX"].get<int>()});
                require(!span.bytes.empty() && span.bytes.size() == span.stops.size(), "Invalid text stops");
            }
        }
    }
    Hit hit(const Json &e, const Hit *anchor = nullptr) const {
        int x = std::max(0, int(floor(coord(e, "x") + .5))), y = offset + std::max(0, int(floor(coord(e, "y") + .5)));
        const Row *near = nullptr;
        double score = INFINITY;
        for (auto &row : rows) {
            if (anchor && anchor->lock && anchor->cell != row.begin) continue;
            double distance = foil_input::distance(x,y,row.x,row.y,row.w,row.h);
            if (distance < score) {
                score = distance;
                near = &row;
            }
        }
        require(near, "Missing reader row");
        unsigned byte = near->begin;
        for (auto &span : near->spans) {
            size_t k = 0;
            while (k + 1 < span.stops.size() && !foil_input::before(x,span.stops[k],span.stops[k+1]))
                ++k;
            byte = span.bytes[k];
            if (x <= span.end) break;
        }
        return {byte, near->begin, near->lock};
    }
};
struct Preview {
    string id;
    std::shared_ptr<const Reader> reader;
    Reader::Hit start{};
    unsigned end = 0;
    float top = 0, bottom = 0;
    bool crossed = false;
    Json last;
    void begin(const Item &item, std::shared_ptr<const Reader> geometry, const Json &event) {
        if (geometry->rows.empty()) return;
        id = item.id;
        reader = geometry;
        start = reader->hit(event);
        end = start.byte;
        top = item.drag_top_edge;
        bottom = item.h - item.drag_bottom_edge;
    }
    bool advance(Json &event) {
        if (!reader || event.at("type") != "drag" || event.at("id") != id) return false;
        last = nullptr;
        if (crossed) event["linkGesture"] = "drag";
        if (event.at("phase") != "move") return false;
        auto y = std::round(coord(event, "y"));
        if (placement::readerEdge(y, top, bottom)[0]) return false;
        end = reader->hit(event, &start).byte;
        crossed |= start.byte != end;
        last = event;
        return true;
    }
    bool mark(vector<Item> &items) const {
        auto at = std::find_if(items.begin(), items.end(), [&](auto &i) { return i.id == id; });
        if (at == items.end()) return false;
        if (crossed) at->latest_drag = true;
        string pane = at->pane;
        auto clip = at->clip;
        float x = at->x, y = at->y - reader->offset;
        unsigned lo = std::min(start.byte, end), hi = std::max(start.byte, end);
        unordered_map<string, Rect> marks;
        for (auto &row : reader->rows) {
            if (start.lock && row.begin != start.cell) continue;
            for (auto &s : row.spans) {
                if (!placement::selected(lo, hi, s.bytes.front(), s.bytes.back())[0]) continue;
                float left = s.at(lo), right = s.at(hi);
                if (right > left) marks.emplace(s.before, Rect{x + left, y + row.y, right - left, float(row.h)});
            }
        }
        vector<Item> painted;
        painted.reserve(items.size() + marks.size());
        for (auto &i : items) {
            if (i.pane == pane) {
                if (i.id.ends_with("/highlight")) continue;
                if (auto m = marks.find(i.id); m != marks.end()) {
                    auto r = m->second;
                    Item &mark = painted.emplace_back();
                    mark.id = i.id + "/highlight";
                    mark.kind = "group";
                    mark.enabled = mark.live = true;
                    mark.font = "goo-Sans400";
                    mark.size = 14;
                    mark.ink = 0x273128;
                    mark.pane = pane;
                    mark.clip = clip;
                    mark.x = r.x;
                    mark.y = r.y;
                    mark.w = r.w;
                    mark.h = r.h;
                    mark.fill = reader->fill;
                    mark.stroke = -1;
                    marks.erase(m);
                }
            }
            painted.push_back(std::move(i));
        }
        require(marks.empty(), "Highlight lost its paint target");
        items.swap(painted);
        return true;
    }
};

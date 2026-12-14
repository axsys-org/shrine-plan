// Stage arguments are UTF-8 cords. Project only the scalar metadata and
// newly mounted nodes. Keep the previous normalized PLAN row rooted in Enki.
Value stage(const string &token, const string &op, const string &x = "", const string &y = "", const string &key = "",
            const string &time = "", const string &w = "", const string &h = "", const string &flags = "") {
    const char *args[] = {token.c_str(), op.c_str(), x.c_str(), y.c_str(),    key.c_str(),
                          time.c_str(),  w.c_str(),  h.c_str(), flags.c_str()};
    Value result = goo_call(9, args);
    if (!result) throw std::runtime_error(pin_error());
    return result;
}

#include "placement.hpp"

#include "reader.hpp"

struct Binding {
    string id;
    bool detailed = false, reflected = false;
};
struct Node {
    uint64_t stamp = 0;
    Item item{};
    Binding bind;
    bool fixed = false;
    string panel, anchor, boundary, placement, scope, parent;
    int gap = -1, step = -1, steps = 0;
    ScrollPane pane{};
    std::shared_ptr<const Reader> reader;
    Node() = default;
    explicit Node(Borrow j, bool paneRecord = false) {
        if (!goo_scene::decode_item(j, item)) throw std::runtime_error("Invalid prepared item " + j.value("id", ""));
        if (paneRecord) item.kind = "scroll-pane";
        // Foil permits coalescing only when no other property depends on this value.
        item.live = !j.value("retainValue", false);
        bind = {j.value("bindingId", ""), j.value("detailedInput", false), j.value("reflectedInput", false)};
        fixed = j.value("fixed", false) || item.modal;
        panel = j.value("overlayPanel", "");
        if (j.contains("readerGeometry") && !item.selection_line)
            reader = std::make_shared<Reader>(j["readerGeometry"]);
        if (j.contains("anchorId")) {
            anchor = j["anchorId"].get<string>();
            boundary = j.value("boundaryId", "");
            placement = j.value("placement", "");
            gap = j.value("gap", -1);
        }
        if (!panel.empty()) {
            step = j.value("arrowStep", -1);
            steps = j.value("arrowSteps", 0);
        }
        if (item.kind == "scroll-pane") {
            scope = j.value("filterScope", "");
            parent = j.value("parent", "");
            pane.id = item.id;
            pane.modal = item.modal;
            pane.batch_wheel = j.value("wheelBatch", false);
            pane.horizontal = j.value("horizontal", false);
            require(goo_scene::scroll_integer(j, "offset", pane.offset) &&
                        goo_scene::scroll_integer(j, "maxOffset", pane.maximum) &&
                        goo_scene::scroll_integer(j, "lineStep", pane.step) && pane.offset <= pane.maximum && pane.step,
                    "Invalid prepared scroll pane");
        }
    }
    Rect box() const { return {item.x, item.y, item.w, item.h}; }
};
struct Bank {
    struct Part {
        string id, label, text;
        bool caption;
    };
    struct Record {
        vector<Part> parts;
        vector<string> keys;
    };
    unordered_map<string, Record> records;
    std::array<char, 256> fold{};
    vector<std::pair<unsigned, unsigned>> slices;
    explicit Bank(Borrow source) {
        for (unsigned i = 0; i < 256; ++i)
            fold[i] = char(i);
        auto map = source["fold"];
        for (unsigned i = 0; i < map.size(); ++i) {
            auto pair = goo_at(map.payload(), i);
            fold[(unsigned char)text(goo_at(pair, 0)).at(0)] = Borrow{goo_at(pair, 1)}.get<string>().at(0);
        }
        for (auto slice : source["slices"])
            slices.emplace_back(slice.at(0).natural(), slice.at(1).natural());
        for (auto row : source["rows"]) {
            Record r;
            for (auto n : row["nodes"])
                r.parts.push_back(
                    {n["id"].get<string>(), n.value("label", ""), n.value("text", ""), n.contains("text")});
            r.keys = row["keys"].get<vector<string>>();
            records.emplace(r.parts.at(0).id, std::move(r));
        }
    }
};

struct Filter {
    vector<const vector<Bank::Part> *> rows;
    unordered_map<string, vector<unsigned>> hits;
    vector<Node> base, prev, next;
    Node empty;
    vector<unsigned> parts;
    vector<vector<string>> links;
    size_t field = 0, counter = 0, start = 0;
    int columns, pitch, capacity, w, h;
    string scope;
    std::array<char, 256> fold{};
    Filter(Borrow plan, const Bank &bank, const vector<Node> &nodes, size_t pane, int width, int height)
        : base(nodes), empty(plan["empty"]), parts(plan["parts"].get<vector<unsigned>>()),
          links(plan["links"].get<vector<vector<string>>>()), start(pane + 1), columns(plan["columns"].get<int>()),
          pitch(plan["pitch"].get<int>()), capacity(plan["capacity"].get<int>()), w(width), h(height),
          scope(nodes.at(pane).scope), fold(bank.fold) {
        for (auto j : plan["previous"])
            prev.emplace_back(j);
        for (auto j : plan["next"])
            next.emplace_back(j);
        auto input = plan["field"].get<string>(), label = plan["count"].get<string>();
        for (size_t i = 0; i < pane; ++i) {
            if (nodes[i].item.id == input) field = i;
            if (nodes[i].item.id == label) counter = i;
        }
        for (auto key : plan["rows"]) {
            const auto &r = bank.records.at(key.get<string>());
            unsigned index = rows.size();
            rows.push_back(&r.parts);
            for (const auto &word : r.keys) {
                for (auto [begin, end] : bank.slices) {
                    if (end > word.size()) break;
                    auto &list = hits[word.substr(begin, end - begin)];
                    if (list.empty() || list.back() != index) list.push_back(index);
                }
            }
        }
    }
    void apply(vector<Node> &out, const string &value, unsigned request) const {
        if (value.empty() && !request) {
            out = base;
            return;
        }
        string key = value;
        for (char &c : key)
            c = fold[(unsigned char)c];
        auto found = hits.find(key);
        size_t total = found == hits.end() ? 0 : found->second.size();
        out.assign(base.begin(), base.begin() + start);
        out.reserve(base.size() + parts.size() * columns);
        out[field].item.value = value;
        out[counter].item.lines.at(0).text = std::to_string(total);
        auto &pane = out[start - 1];
        auto [pos, max, first, count, shift, page, pages] =
            placement::index(request, total, columns, pitch, pane.item.h);
        pane.pane.offset = pos;
        pane.pane.maximum = max;
        for (int i = 0; i < count; i++) {
            const auto &row = *rows.at(found->second.at(first + i));
            bool extra = i >= capacity;
            float dy = (extra ? pane.item.h : 0) - shift;
            size_t slot = start + (extra ? i - capacity : i) * parts.size();
            for (unsigned part : parts) {
                Node &node = out.emplace_back(base.at(slot++));
                Item &item = node.item;
                auto &props = row.at(part);
                item.id = props.id;
                if (!node.bind.id.empty()) node.bind.id = item.id;
                if (!props.label.empty()) item.label = props.label;
                item.y += dy;
                for (auto &line : item.lines)
                    line.baseline += dy;
                if (props.caption) item.lines.at(0).text = props.text;
            }
        }
        if (!count) out.push_back(empty);
        auto link = [&](const vector<Node> &pair, size_t n) {
            Node &btn = out.emplace_back(pair.at(0));
            btn.bind.id = btn.item.id = links.at(n).at(0);
            out.emplace_back(pair.at(1)).item.id = links.at(n).at(1);
        };
        if (page) link(prev, page - 1);
        if (page + 1 < pages) link(next, page + 1);
    }
};

#include "effects.hpp"

struct Gallery {
    string token, story = env("GOO_STORY"), page = env("GOO_PAGE"), body, rail, marker, dismiss, def;
    int width = 0, height = 0, inset, gap, lineStep;
    double offset = 0;
    uint64_t start = ns(), calls = 0, decoded = 0, reused = 0;
    Json meta;
    std::optional<Bank> bank;
    vector<uint64_t> stamps;
    uint64_t kept = 0;
    string comparison;
    Preview preview;
    unordered_map<string, std::array<int, 2>> modes;
    vector<Node> nodes, filtered;
    unordered_map<string, Binding> bindings;
    std::unique_ptr<Filter> filter;
    bool active = false, pending = false;
    std::optional<string> search, scroll;
    std::ofstream trace;
    bool viewportOnly = false;
    const vector<Node> &model() const { return pending ? filtered : nodes; }
    Gallery() {
        Borrow spec{stage("", "project", "place", "", "", "1")};
        auto code = spec["code"].get<vector<unsigned char>>();
        require(digest(string(code.begin(), code.end())) == placement::hash,
                "Rebuild native Foil geometry for this pin");
        inset = spec["inset"].get<int>();
        gap = spec["gap"].get<int>();
        lineStep = spec["lineStep"].get<int>();
        body = spec["body"].get<string>();
        rail = spec["rail"].get<string>();
        marker = spec["marker"].get<string>();
        dismiss = spec["dismiss"].get<string>();
        auto placements = spec["placements"];
        for (unsigned i = 0; i < placements.size(); ++i) {
            auto pair = goo_at(placements.payload(), i);
            Borrow mode{goo_at(pair, 1)};
            modes[text(goo_at(pair, 0))] = {mode.at(0).get<int>(), mode.at(1).get<int>()};
        }
        def = spec["defaultPlacement"].get<string>();
        if (!env("GOO_GALLERY_TRACE").empty()) {
            trace.open(env("GOO_GALLERY_TRACE"), std::ios::app);
            require(trace.good(), "Cannot open gallery trace");
            viewportOnly = !env("GOO_TRACE_VIEWPORT").empty();
        }
    }
    void prepare(const string &op, const string &id, const string &value, bool bare = false) {
        ++calls;
        const string flags = string("00000000|") + (bare ? "projection" : "binding") + "||0|0|0|0|0|0|1000|0|" + id;
        Value result = stage(token, op, "0", "0", value, std::to_string(1 + (ns() - start) / 1000000),
                             std::to_string(width), std::to_string(height), flags);
        require(goo_tag(result) == Object, "Expected a Foil scene");
        Value props = goo_at(result, 0), items = 0, scrollPanes = 0;
        Json next = Json::object();
        bool gotToken = false;
        for (unsigned k = 0; k < goo_count(props); k++) {
            Value pair = goo_at(props, k), v = goo_at(pair, 1);
            string name = text(goo_at(pair, 0));
            if (name == "token") {
                token = text(goo_at(v, 0));
                gotToken = true;
            } else if (name == "items")
                items = goo_at(v, 0);
            else if (name == "scrollPanes")
                scrollPanes = v;
            else if (!bare)
                next[name] = project(v);
        }
        require(gotToken, "Missing Foil stage token");
        if (bare) return;
        if (meta.empty() || next.at("page") != meta.at("page")) offset = 0;
        meta = std::move(next);
        const unsigned n = goo_count(items);
        require(n <= 8192, "Too many paint nodes");
        Value old = goo_previous();
        unsigned index = n;
        size_t pane = 0;
        nodes.resize(n);
        for (unsigned k = 0; k < n; k++) {
            Value node = goo_at(items, k);
            if (goo_same(goo_at(old, k), node))
                ++reused;
            else {
                ++decoded;
                Borrow record{node};
                if (record.contains("retainedFilter")) index = k;
                nodes[k] = Node(record);
                nodes[k].stamp = decoded;
            }
            if (!nodes[k].scope.empty()) pane = k;
        }
        goo_retain(items);
        if (scrollPanes)
            for (auto p : Borrow{scrollPanes})
                nodes.emplace_back(p, true);
        if (index < n) {
            if (!bank) bank.emplace(Borrow{stage("", "project", "filter-records", "", "", "1")});
            // Loading the bank can move the heap. Resolve the rooted row again.
            Borrow record{goo_at(goo_previous(), index)};
            filter = std::make_unique<Filter>(record["retainedFilter"], *bank, nodes, pane, width, height);
        }
        active = filter && pane && filter->scope == nodes[pane].scope && width == filter->w && height == filter->h &&
                 nodes[pane].item.id == filter->base[filter->start - 1].item.id;
        if (active &&
            (filter->field >= nodes.size() || nodes[filter->field].item.id != filter->base[filter->field].item.id))
            active = false;
    }
    void dispatch(string op, string id = "", string value = "") {
        if (active && ((op == "input" && id == filter->base[filter->field].bind.id) ||
                       (op == "scroll" && id == filter->base[filter->start - 1].bind.id))) {
            if (op == "input") {
                search = value;
                scroll.reset();
            } else
                scroll = value;
            filter->apply(filtered, search ? *search : nodes[filter->field].item.value,
                          scroll ? std::stoul(*scroll) : 0);
            pending = true;
            return;
        }
        if (pending) {
            if (search) prepare("input", filter->base[filter->field].bind.id, *search, true);
            if (scroll) prepare("scroll", filter->base[filter->start - 1].bind.id, *scroll, true);
            pending = false;
            search.reset();
            scroll.reset();
        }
        prepare(op, id, value);
        if (meta.contains("platformBinding")) prepare("platform", meta.at("platformBinding"), "native");
        if (meta.contains("notificationCapabilityBinding"))
            prepare("notification-capability", meta.at("notificationCapabilityBinding"),
                    access("/usr/bin/notify-send", X_OK) ? "false" : "true");
        for (auto key : {"calendarDateBinding", "calendarLocalTimeBinding"})
            if (meta.contains(key)) {
                auto t = time(nullptr);
                tm local;
                localtime_r(&t, &local);
                char date[32];
                bool day = string(key) == "calendarDateBinding";
                strftime(date, sizeof(date), day ? "%Y-%m-%d" : "%H:%M:%S", &local);
                prepare(day ? "clock-date" : "clock-time", meta.at(key), date);
            }
    }
    struct Panel {
        Rect rect, anchor;
        float dx, dy;
        int edgeX, edgeY;
        std::optional<Rect> clip;
    };
    void paint(Frame frame) {
        const auto &source = model();
        bool content = meta.contains("contentViewport"), modal = false;
        Rect view{};
        if (content) require(goo_scene::rect(meta.at("contentViewport"), view), "Invalid body viewport");
        auto fixed = [&](const Node &n) {
            return n.fixed || n.item.interaction == dismiss || n.item.id.starts_with(rail);
        };
        vector<const Node *> overlays;
        double bottom = view.y;
        for (auto &n : source) {
            modal |= n.item.modal;
            if (n.item.kind == marker)
                overlays.push_back(&n);
            else if (content && !fixed(n) && n.panel.empty() && n.pane.id.empty())
                bottom = std::max(bottom, double(n.item.y + n.item.h));
        }
        bindings.clear();
        frame.items.reserve(source.size());
        const size_t previously = stamps.size();
        stamps.resize(source.size());
        float compareWidth = width;
        string compareScope;
        if (content) {
            auto [pos, limit] = placement::limits(offset, bottom, view.y + view.h);
            offset = pos;
            if (limit) frame.panes.push_back({body, view, int(pos), int(limit), lineStep});
        }
        unordered_map<string, Panel> panels;
        auto lookup = [&](const string &id) -> std::optional<Rect> {
            for (auto &n : source)
                if (n.item.id == id) {
                    Rect r = n.box();
                    if (!n.panel.empty()) {
                        auto p = panels.find(n.panel);
                        if (p == panels.end()) return {};
                        r.x += p->second.dx;
                        r.y += p->second.dy;
                    } else if (!n.fixed)
                        r.y -= offset;
                    return r;
                }
            return {};
        };
        for (auto *n : overlays) {
            auto anchor = lookup(n->anchor);
            if (!anchor) continue;
            Rect area{float(inset), float(inset), float(std::max(0, width - 2 * inset)),
                      float(std::max(0, height - 2 * inset))};
            Panel p{};
            if (!n->boundary.empty()) {
                auto boundary = lookup(n->boundary);
                if (!boundary) continue;
                area = boundary->intersect(view).intersect(area);
                p.clip = area;
            }
            if (area.w <= 0 || area.h <= 0) continue;
            auto &m = modes.at(modes.contains(n->placement) ? n->placement : def);
            int space = n->gap < 0 ? gap : n->gap;
            auto &i = n->item;
            auto [x, ex] = placement::axis(anchor->x, anchor->w, i.w, area.x, area.w, space, m[0]);
            auto [y, ey] = placement::axis(anchor->y, anchor->h, i.h, area.y, area.h, space, m[1]);
            p.rect = {float(x), float(y), i.w, i.h};
            p.anchor = *anchor;
            p.dx = x - i.x;
            p.dy = y - i.y;
            p.edgeX = ex;
            p.edgeY = ey;
            panels.emplace(i.id, p);
        }
        for (auto &n : source) {
            auto &i = n.item;
            if (i.kind == marker) continue;
            bool pane = !n.pane.id.empty();
            bool moving = content && !fixed(n) && n.panel.empty();
            auto panel = panels.find(n.panel);
            if (!n.panel.empty() && panel == panels.end()) continue;
            auto clip = i.clip;
            Rect r = n.box();
            if (panel != panels.end()) {
                auto &p = panel->second;
                r.x += p.dx;
                r.y += p.dy;
                if (clip) {
                    clip->x += p.dx;
                    clip->y += p.dy;
                }
                if (p.clip) clip = clip ? clip->intersect(*p.clip) : p.clip;
                if (n.step >= 0) {
                    auto [x, w] =
                        placement::arrow(p.anchor.x, p.anchor.w, p.rect.x, p.rect.w, p.edgeX, n.step, n.steps);
                    auto [y, h] =
                        placement::arrow(p.anchor.y, p.anchor.h, p.rect.y, p.rect.h, p.edgeY, n.step, n.steps);
                    r = {float(x), float(y), float(w), float(h)};
                }
            } else if (moving) {
                r.y -= offset;
                if (pane) {
                    auto [y, h] = placement::cut(r.y, r.h, view.y, view.h);
                    if (!h) continue;
                    r.y = y;
                    r.h = h;
                } else {
                    if (clip) {
                        clip->y -= offset;
                        clip = clip->intersect(view);
                    } else
                        clip = view;
                    if (!clip->w || !clip->h || !placement::visible(r.y, r.h, view.y, clip->y, clip->h)[0]) continue;
                }
            }
            if (pane) {
                if (!n.scope.empty()) {
                    compareWidth = r.w;
                    compareScope = n.scope;
                }
                auto &p = frame.panes.emplace_back(n.pane);
                p.rect = r;
                if (!n.parent.empty()) {
                    for (size_t k = 0; k + 1 < frame.panes.size(); ++k)
                        if (frame.panes[k].id == n.parent) p.parent = k;
                    require(p.parent >= 0, "Unknown parent pane");
                }
            } else {
                // Move unchanged renderer allocations, including shaped lines.
                // Editors stay available for the renderer's offscreen focus handoff.
                size_t k = frame.items.size();
                uint64_t stamp = pending || i.editable() || i.shimmer_once ? 0 : n.stamp;
                if (stamp && k < previously && k < frame.count && stamps[k] == stamp) {
                    frame.items.emplace_back(std::move(frame.old[k]));
                    ++kept;
                } else
                    frame.items.emplace_back(i);
                stamps[k] = stamp;
                Item &item = frame.items.back();
                move_item(item, r.x - item.x, r.y - item.y);
                item.w = r.w;
                item.h = r.h;
                item.clip = clip;
                if (i.id == "catalog/divider") compareWidth = r.w;
            }
            if ((!modal || i.modal || i.interaction == dismiss) && i.enabled &&
                (i.action || i.observe_hover || i.interaction == "hover" || pane)) {
                require(!i.id.empty() && !n.bind.id.empty() && bindings.emplace(i.id, n.bind).second,
                        "Ambiguous binding " + i.id);
            }
        }
        stamps.resize(frame.items.size());
        if (compare) {
            string line =
                meta.value("page", "") + " " + compareScope + " " + std::to_string(std::lround(compareWidth)) + "\n";
            if (line != comparison) {
                comparison = line;
                (void)write(3, line.data(), line.size());
            }
        }
    }
    bool compare = !env("GOO_COMPARE").empty();
    void handle(const Json &e) {
        string op = e.at("type"), id = e.value("id", ""), value;
        if (op == "viewport") {
            int w = integer(e.at("width")), h = integer(e.at("height"));
            if (w == width && h == height) return;
            bool first = !width;
            width = w;
            height = h;
            dispatch(first ? "init" : "resize", story, first && story == "catalog" ? page : "");
            if (first && story == "catalog" && page.find('/') != string::npos)
                require(meta.at("page") == "catalog/" + page, "Unknown Foil gallery route");
            return;
        }
        if (op == "scroll" && id == body) {
            offset = integer(e.at("offset"));
            return;
        }
        if (op == "tick" && (meta.value("tick", false) || meta.contains("wakeAfterMs"))) {
            dispatch(op, "", std::to_string((ns() - start + 500000) / 1000000));
            return;
        }
        if (((op == "windowState" || op == "windowCloseRequested") && meta.contains("windowChrome")) ||
            (op == "motionPreference" && meta.value("watchMotionPreference", false)) ||
            (op == "audioLevel" && meta.value("captureAudioLevel", false))) {
            dispatch(op, "", e.dump());
            return;
        }
        if (op == "window-key") {
            if (meta.contains("windowKeys"))
                for (auto &key : meta.at("windowKeys"))
                    if (key == e.at("key")) {
                        dispatch(op, "", key);
                        return;
                    }
            return;
        }
        auto at = bindings.find(id);
        if (at == bindings.end()) return;
        const Binding &bind = at->second;
        if (op == "input") {
            if (bind.detailed && e.contains("editBegin") && e.contains("editEnd")) {
                op = "input-detail";
                value = e.dump();
            } else
                value = e.at("value");
        } else if (op == "key") {
            value = e.at("key");
            if (e.value("shift", false) && !value.starts_with("Shift+")) value = "Shift+" + value;
        } else if (op == "hover" || op == "focus") {
            for (auto &n : model())
                if (n.item.id == id) {
                    if (op == "focus" && !n.item.notify_tab_focus) return;
                    if (op == "hover" && !n.item.observe_hover && n.item.interaction != "hover") return;
                    break;
                }
            if (op == "hover") value = e.at("inside").dump();
        } else if (op == "combo")
            value = e.at("action");
        else if (op == "scroll")
            value = std::to_string(integer(e.at("offset")));
        else if (op == "drag") {
            Json motion = e;
            if (!e.contains("timeMs")) motion["timeMs"] = ns() / 1000000;
            if (bind.reflected)
                for (auto &n : model())
                    if (n.item.id == id) {
                        motion["x"] = n.item.w - coord(e, "x");
                        motion["dx"] = -coord(e, "dx");
                        break;
                    }
            value = motion.dump();
        } else if (op != "activate" && op != "input-focus" && op != "dismiss")
            value = e.dump();
        dispatch(op, bind.id, value);
    }
    Json event(Json e, Frame frame) {
        if (e.contains("drafts")) {
            for (auto &[id, value] : e.at("drafts").items()) {
                const auto &binding = bindings.at(id);
                auto it = std::find_if(nodes.begin(), nodes.end(), [&](auto &n) { return n.item.id == id; });
                require(it != nodes.end() && !it->item.live && !pending, "Unexpected retained value");
                prepare("input", binding.id, str(value), true);
                it->item.value = str(value);
                it->stamp = 0;
            }
        }
        bool moving = preview.advance(e);
        if (!moving) {
            if (!preview.last.is_null()) handle(preview.last);
            bool crossed = preview.crossed;
            preview = {};
            handle(e);
            if (e.value("phase", "") == "begin")
                for (const Node &n : model()) {
                    if (n.reader && e.at("id") == n.item.id) {
                        preview.begin(n.item, n.reader, e);
                        break;
                    }
                }
            if (e.value("phase", "") == "move") preview.crossed = crossed;
        }
        paint(frame);
        if (moving && preview.mark(frame.items)) stamps.clear();
        Json out = meta;
        out["draftBatchVersion"] = 1;
        out["draftsApplied"] = true;
        for (auto k : {"announcement", "focusTarget", "openUrl", "copyText", "consoleMessage", "saveFile",
                       "desktopNotification", "windowCommand", "startAudioLevel", "editorCommand"})
            meta.erase(k);
        if (trace.is_open() && (!viewportOnly || e.at("type") == "viewport")) {
            auto row = frame.trace(out);
            row["event"] = e;
            row["retained"] = {{"calls", calls}, {"decoded", decoded}, {"reused", reused}, {"kept", kept}};
            trace << row.dump() << std::endl;
        }
        effects(e, out, token);
        return out;
    }
};

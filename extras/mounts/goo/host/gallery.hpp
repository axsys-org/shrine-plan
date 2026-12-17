// Stage arguments are UTF-8 cords. Project only the scalar metadata and
// newly mounted nodes. Keep the previous normalized PLAN row rooted in Enki.
Value stage(PinSession *vm, const string &token, const string &op, const string &x = "", const string &y = "", const string &key = "",
            const string &time = "", const string &w = "", const string &h = "", const string &flags = "") {
    const char *args[] = {token.c_str(), op.c_str(), x.c_str(), y.c_str(),    key.c_str(),
                          time.c_str(),  w.c_str(),  h.c_str(), flags.c_str()};
    Value result = goo_call(vm, 9, args);
    if (!result) throw std::runtime_error(goo_error(vm));
    return result;
}

#include "placement.hpp"

#include "reader.hpp"

struct Binding {
    string id;
    bool detailed = false, reflected = false, inputPatch = false;
};
struct Node {
    uint64_t stamp = 0;
    Item item{};
    Binding bind;
    bool fixed = false, paintOnlyHover = false;
    int hoverFill = -2, hoverInk = -2;
    Json hoverText;
    int preparedFrom = -1, preparedTo = -1;
    string hoverGroup, panel, anchor, boundary, placement, scope, parent;
    int gap = -1, step = -1, steps = 0;
    ScrollPane pane{};
    std::shared_ptr<const Reader> reader;
    std::optional<Rect> scrollClip;
    Node() = default;
    explicit Node(Borrow j, bool paneRecord = false) {
        if (j.keys == UINT64_MAX) j.keys = goo_keys(j.payload());
        if (!goo_scene::decode_item(j, item)) throw std::runtime_error("Invalid prepared item " + j.value("id", ""));
        if (paneRecord) item.kind = "scroll-pane";
        // Foil permits coalescing only when no other property depends on this value.
        item.live = !j.value("retainValue", false);
        bind = {j.value("bindingId", ""), j.value("detailedInput", false), j.value("reflectedInput", false),
                j.value("inputPatch", false)};
        hoverGroup = j.value("hoverGroup", "");
        hoverFill = pigment(j, "hoverFill", -2);
        hoverInk = pigment(j, "hoverInk", -2);
        paintOnlyHover = !item.observe_hover && (j.value("paintOnlyHover", false) || item.interaction != "hover");
        if (paintOnlyHover && item.action && (hoverFill != -2 || hoverInk != -2)) item.observe_hover = true;
        if (j.contains("hoverText")) {
            hoverText = project(j["hoverText"].raw);
            require(hoverText.is_object() && item.lines.size() == 1, "Expected a hover caption");
        }
        fixed = j.value("fixed", false) || item.modal;
        panel = j.value("overlayPanel", "");
        if (j.contains("readerGeometry") && !item.selection_line)
            reader = std::make_shared<Reader>(j["readerGeometry"]);
        if (j.contains("scrollClip"))
            require(goo_scene::rect(j["scrollClip"], scrollClip.emplace()), "Invalid content crop");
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
            if (j.contains("preparedFrom"))
                require(goo_scene::scroll_integer(j, "preparedFrom", preparedFrom) &&
                            goo_scene::scroll_integer(j, "preparedTo", preparedTo) && preparedFrom <= pane.offset &&
                            pane.offset <= preparedTo && preparedTo <= pane.maximum,
                        "Invalid prepared scroll range");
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
    std::array<std::unique_ptr<SceneOutline>, emitted::goo_outlines::count> paths;
    PinSession *vm;
    Models& models;
    unordered_map<string, std::unique_ptr<Mesh>> meshes;
    Mesh* mounted = nullptr;
    string meshPage, meshKey;
    string observerPage;
    unsigned seenReport = 0;
    std::unique_ptr<Profile> profile;
    bool fullProjection = std::getenv("GOO_FULL_PROJECTION");
    string hovered;
    // One absolute translation over a Foil-declared interval. The next
    // semantic input observes it before running against the session.
    struct Translation {
        string pane, binding;
        int position = 0, delta = 0;
        bool horizontal = false;
        Rect viewport{};
        Rect place(const Item &i) const {
            Rect r{i.x, i.y, i.w, i.h};
            if (delta && i.pane == pane) (horizontal ? r.x : r.y) -= delta;
            return r;
        }
    } shift;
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
    // Groups are ordinary prepared subtrees in local coordinates. The PLAN
    // row owns their data. Indices survive a collection, borrowed addresses don't.
    struct Group {
        unsigned record;
        size_t first;
        float x, y;
        int track;
        unsigned row;
        bool cropX;
    };
    unordered_map<string, Group> groups;
    uint64_t paintId = 0;
    unsigned paintFirst = 0;
    float paintEdge = 0;
    vector<Node> nodes, filtered, scratch;
    unordered_map<string, Binding> bindings;
    std::unique_ptr<Filter> filter;
    bool active = false, pending = false;
    std::optional<string> search, scroll;
    std::ofstream trace;
    bool viewportOnly = false;
    const vector<Node> &model() const { return pending ? filtered : nodes; }
    Gallery(PinSession *vm, const char *route, Models& models) : vm(vm), models(models) {
        if (goo_profiling() && !fullProjection) profile = std::make_unique<Profile>(vm, nullptr, placement::profile_symbols);
        if (route) {
            page = route;
            compare = false; // The optional reference process follows the first window.
        }
        Borrow spec{stage(vm, "", "project", "place", "", "", "1")};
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
        if (string path = env("GOO_GALLERY_TRACE"); !path.empty()) {
            trace.open(route ? path + ".second" : path, std::ios::app);
            require(trace.good(), "Cannot open gallery trace");
            viewportOnly = !env("GOO_TRACE_VIEWPORT").empty();
        }
    }
    // Foil has already committed the edit. These writes affect neither
    // layout nor bindings. A full projection can replace them at any time.
    void applyChanges(Borrow changes) {
        require(changes.is_array(), "Missing Foil input changes");
        for (Borrow change : changes) {
            string id = change["id"].get<string>();
            auto it = std::find_if(nodes.begin(), nodes.end(), [&](auto &node) { return node.item.id == id; });
            require(it != nodes.end(), "Missing retained input target " + id);
            Item &item = it->item;
            if (change.contains("value")) {
                require(item.kind == "input", "Expected an input");
                item.value = change["value"].get<string>();
            } else {
                require(item.kind == "text" && item.lines.size() == 1, "Expected a single caption");
                item.lines[0].text = change["text"].get<string>();
                item.lines[0].paint.reset();
            }
            // goo_previous(vm) still holds the last complete projection.
            it->stamp = 0;
        }
    }
    void prepare(const string &op, const string &id, const string &value, bool bare = false) {
        ++calls;
        const string flags = string("00000000|") + (bare ? "projection" : "binding") + "||0|0|0|0|0|0|1000|0|" + id;
        auto call = [&] { return stage(vm, token, op, "0", "0", value, std::to_string(1 + (ns() - start) / 1000000),
                                        std::to_string(width), std::to_string(height), flags); };
        Value result = profile ? profile->measure(call) : call();
        consume(result, op, bare);
        if (profile) {
            auto snapshot = [&](bool compact) {
                return stage(vm, token, "@dependencies", "", "", "", "", "", "", compact ? "compact" : "sample");
            };
            profile->save(op, snapshot, 0, meta.value("page", string{}));
        }
    }
    void consume(Value result, const string &op, bool bare) {
        require(goo_tag(result) == Object, "Expected a Foil scene");
        Value props = goo_at(result, 0), items = 0, scrollPanes = 0, changes = 0;
        Json next = Json::object();
        emitted::PaintScope scope{};
        bool gotToken = false;
        for (unsigned k = 0; k < goo_count(props); k++) {
            Value pair = goo_at(props, k), v = goo_at(pair, 1);
            string name = text(goo_at(pair, 0));
            if (name == "token") {
                token = text(goo_at(v, 0));
                gotToken = true;
            } else if (name == "changes" && op == "input-patch")
                changes = v;
            else if (name == "paintScope")
                scope = emitted::paint_scope(v);
            else if (name == "items")
                items = goo_at(v, 0);
            else if (name == "scrollPanes")
                scrollPanes = v;
            else if (!bare)
                next[name] = project(v);
        }
        require(gotToken, "Missing Foil stage token");
        if (bare) return;
        if (changes) return applyChanges(Borrow{changes});
        if (meta.empty() || next.at("page") != meta.at("page")) offset = 0;
        meta = std::move(next);
        if (mounted && meta.at("page") != meshPage) {
            mounted = nullptr;
            meshes.clear();
        }
        const unsigned n = goo_count(items);
        require(n <= 8192, "Too many paint nodes");
        Value old = goo_previous(vm);
        unsigned index = n;
        size_t pane = 0;
        auto previous = std::move(groups);
        groups.clear();
        const bool stable = scope.id == paintId && scope.first == paintFirst;
        const bool fixedEdge = stable && scope.edge == paintEdge;
        paintId = scope.id;
        paintFirst = scope.first;
        paintEdge = scope.edge;
        // After flattening the first group, record indices no longer address nodes.
        unsigned plain = fixedEdge ? goo_count(old) : 0;
        for (const auto &entry : previous) plain = std::min(plain, entry.second.record);
        if (!previous.empty()) scratch.swap(nodes);
        nodes.reserve(std::max(scratch.size(), size_t(n)));
        size_t written = 0;
        bool styled = false, mirror = false;
        auto append = [&](Borrow record, Node *match, float edge) -> Item & {
            if (written == nodes.size()) nodes.emplace_back();
            auto &out = nodes[written++];
            if (match && match->stamp) {
                if (&out != match) out = std::move(*match);
                ++reused;
            } else {
                record.keys = goo_keys(record.payload());
                emitted::PaintRow r{record.payload(), record.keys, 0};
                if (styled) record.colors = emitted::paint_colors(r, scope);
                out = Node(record);
                if (unsigned index = record.value("pathIndex", 0u)) {
                    require(index <= paths.size(), "Unknown geometry pin");
                    auto &slot = paths[index - 1];
                    if (!slot) {
                        slot = std::make_unique<SceneOutline>();
                        slot->ink = ~0u;
                        require(emitted::goo_outlines::load(index, slot->path), "Invalid geometry pin");
                    }
                    out.item.outline = slot.get();
                }
                if (mirror) {
                    auto &i = out.item;
                    const auto m = emitted::paint_mirror(r, edge, i.x, i.w);
                    i.x = m.x;
                    if (i.clip) i.clip->x = emitted::goo_mirror(edge, i.clip->x, i.clip->w);
                    for (auto &line : i.lines) line.x = emitted::paint_line_x(m, line.x);
                    i.rtl = !i.rtl;
                    out.bind.reflected = true;
                    if (record.contains("lines")) i.text_end = !m.field;
                    if (m.field) {
                        i.shaped_text = true;
                        i.input_alignment = m.align == 1 ? "center" : m.align ? "right" : "";
                    }
                }
                out.stamp = ++decoded;
            }
            if (!out.scope.empty()) pane = written - 1;
            return out.item;
        };
        // Sibling bands can share one immutable track vector. Borrow it only
        // during this projection, before another call can move the PLAN heap.
        struct Track {
            string id;
            float x = 0, start = 0, width = 0;
        };
        Value layout = 0;
        vector<Track> tracks;
        for (unsigned k = 0; k < n; k++) {
            styled = scope.id && k >= scope.first;
            mirror = styled && (scope.id & 1);
            Borrow record{goo_at(items, k)};
            if (!record.contains("children")) {
                auto &src = previous.empty() ? nodes : scratch;
                Node *match = written == k && k < plain && k < src.size() && goo_same(goo_at(old, k), record.raw)
                                  ? &src[k] : nullptr;
                if (record.contains("retainedFilter")) index = k;
                append(record, match, scope.edge);
                continue;
            }
            auto id = record["id"].get<string>();
            auto children = record["children"];
            float x = record["x"].get<float>(), y = record["y"].get<float>() - record.value("offset", 0);
            require(!id.empty() && children.is_array(), "Invalid retained group header");
            Rect clip{};
            bool clipped = record.contains("clip");
            if (clipped) require(goo_scene::rect(record["clip"], clip), "Invalid group clip");
            if (mirror) {
                x = scope.edge - x;
                if (clipped) clip.x = emitted::goo_mirror(scope.edge, clip.x, clip.w);
            }
            string owner = record.value("pane", "");
            const Value suffix = record.lookup("bindingSuffix");
            const Value offsets = goo_at(record.lookup("xOffsets"), 0);
            const string context = suffix ? Borrow{suffix}.get<string>() : "";
            auto mount = [&](const string &key, Borrow items, int slot, unsigned row, const Track &track) {
                const float left = x + (mirror ? -track.x : track.x);
                const bool cropX = track.width > 0;
                if (!items.is_array()) throw std::runtime_error("Missing children in " + key + " at row " + std::to_string(row));
                require(written + items.size() + n - k - 1 <= 8192, "Too many retained paint nodes");
                if (!groups.emplace(key, Group{k, written, left, y, slot, row, cropX}).second)
                    throw std::runtime_error("Duplicate retained group " + key);
                auto pos = previous.find(key);
                const Group *prior = !stable || pos == previous.end() ? nullptr : &pos->second;
                bool rebind = false, refit = true;
                if (prior) {
                    Borrow before{goo_at(old, prior->record)};
                    rebind = !goo_same(suffix, before.lookup("bindingSuffix"));
                    if (offsets) refit = !goo_same(offsets, goo_at(before.lookup("xOffsets"), 0));
                    Borrow held = before["children"];
                    if (prior->track >= 0) held = held.at(prior->track).at(prior->row);
                    // Removing an override restores the child's own clip or pane.
                    if ((!clipped && before.contains("clip")) || (owner.empty() && before.contains("pane")) ||
                        (!offsets && before.contains("xOffsets")) || (prior->cropX && !cropX) || !goo_same(held.raw, items.raw))
                        prior = nullptr;
                }
                unsigned child = 0;
                for (Borrow data : items) {
                    Node *held = prior ? &scratch.at(prior->first + child) : nullptr;
                    bool retained = held && held->stamp;
                    auto &i = append(data, held, 0);
                    // Rebind from the original child. A viewport change must
                    // never append to a previous frame's decorated binding.
                    auto &binding = nodes[written - 1].bind.id;
                    if (!binding.empty() && (retained ? rebind : !context.empty())) {
                        if (retained) binding = data["bindingId"].get<string>();
                        binding += context;
                    }
                    float dx = left - (retained ? prior->x : 0), dw = 0;
                    if (offsets && (!retained || refit)) {
                        auto span = emitted::paint_placed({data.payload(), data.keys, 0}, offsets, mirror);
                        dx = left + span.x - i.x;
                        dw = span.w - i.w;
                        i.w = span.w;
                    }
                    move_item(i, dx, y - (retained ? prior->y : 0), dw);
                    if (!owner.empty()) i.pane = owner;
                    if (clipped) i.clip = clip;
                    if (cropX) {
                        require(i.clip.has_value(), "Missing track clip");
                        i.clip->x = mirror ? emitted::goo_mirror(x, track.start, track.width) : x + track.start;
                        i.clip->w = track.width;
                    }
                    ++child;
                }
            };
            if (auto raw = record.lookup("tracks")) {
                Borrow columns{raw};
                require(columns.is_array() && columns.size() == children.size() && columns.size() <= 8192,
                        "Invalid retained tracks");
                if (raw != layout) {
                    layout = raw;
                    tracks.clear();
                    for (auto column : columns)
                        tracks.push_back({column["id"].get<string>(), column["x"].get<float>(),
                                          column["start"].get<float>(), column["width"].get<float>()});
                }
                const unsigned row = record["row"].natural();
                const unsigned count = record.contains("count") ? record["count"].natural() : 1;
                const unsigned first = record.contains("first") ? record["first"].natural() : 0;
                const unsigned stride = count > 1 ? record["stride"].natural() : 0;
                require(count && count <= 8192 && count * tracks.size() <= 8192, "Invalid retained band");
                for (unsigned r = 0; r < count; ++r) {
                    auto key = id + "/" + std::to_string(first + r) + "/";
                    for (unsigned j = 0; j < tracks.size(); ++j)
                        mount(key + tracks[j].id, children.at(j).at(row + r), j, row + r, tracks[j]);
                    y += stride;
                }
            } else
                mount(id, children, -1, 0, {});
        }
        nodes.resize(written);
        scratch.clear();
        goo_retain(vm, items);
        if (scrollPanes)
            for (auto p : Borrow{scrollPanes})
                nodes.emplace_back(p, true);
        if (index < n) {
            if (!bank) bank.emplace(Borrow{stage(vm, "", "project", "filter-records", "", "", "1")});
            // Loading the bank can move the heap. Resolve the rooted row again.
            Borrow record{goo_at(goo_previous(vm), index)};
            filter = std::make_unique<Filter>(record["retainedFilter"], *bank, nodes, pane, width, height);
        }
        active = filter && pane && filter->scope == nodes[pane].scope && width == filter->w && height == filter->h &&
                 nodes[pane].item.id == filter->base[filter->start - 1].item.id;
        if (active &&
            (filter->field >= nodes.size() || nodes[filter->field].item.id != filter->base[filter->field].item.id))
            active = false;
    }
    void dispatch(string op, string id = "", string value = "") {
        if (!shift.pane.empty()) {
            if (op != "scroll" || id != shift.binding)
                prepare("scroll", shift.binding, std::to_string(shift.position), true);
            shift = {};
        }
        if (!fullProjection && active && ((op == "input" && id == filter->base[filter->field].bind.id) ||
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
        if (!meta.contains("capability")) return;
        // Sample once so a date and time requested in sequence agree at midnight.
        const time_t now = time(nullptr);
        tm local{};
        localtime_r(&now, &local);
        for (unsigned count = 0; count < 4 && meta.contains("capability"); ++count) {
            const auto &query = meta.at("capability");
            const string kind = query.value("kind", ""), binding = query.value("binding", "");
            if (binding.empty()) break;
            if (kind == "memory") {
                observerPage = meta.at("page");
                const auto command = query.value("command", "");
                if (!models.request(fs::path(env("GOO_WINDOW_DRIVER")).parent_path().string(), command,
                                    integer(query.at("actor")), integer(query.at("generation")),
                                    integer(query.at("revision"))) && command != "sample")
                    prepare(kind, binding, "busy");
                break;
            } else if (kind == "mesh") {
                auto& slot = meshes[binding];
                if (!slot) slot = models.attach(binding, fs::path(env("GOO_WINDOW_DRIVER")).parent_path().string(),
                                                query.value("asset", ""));
                meshPage = meta.at("page");
                meshKey = binding;
                mounted = slot.get();
                prepare("geometry", binding, mounted->send(query.value("command", ""), integer(query.at("a")),
                                                            integer(query.at("b")), query.value("query", false)));
            } else if (kind == "platform") prepare(kind, binding, "native");
            else if (kind == "notification-capability") prepare(kind, binding, access("/usr/bin/notify-send", X_OK) ? "false" : "true");
            else if (kind == "clock-date" || kind == "clock-time") {
                char value[32];
                if (!strftime(value, sizeof(value), kind == "clock-date" ? "%Y-%m-%d" : "%H:%M:%S", &local)) break;
                prepare(kind, binding, value);
            } else break;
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
        std::string_view hoverGroup;
        double bottom = view.y;
        for (auto &n : source) {
            if (!hovered.empty() && n.item.id == hovered) hoverGroup = n.hoverGroup;
            modal |= n.item.modal;
            if (n.item.kind == marker)
                overlays.push_back(&n);
            else if (content && !fixed(n) && n.panel.empty() && n.pane.id.empty()) {
                double end = n.item.y + n.item.h;
                if (n.item.clip && !n.item.pane.empty()) end = std::min(end, double(n.item.clip->y + n.item.clip->h));
                bottom = std::max(bottom, end);
            }
        }
        bindings.clear();
        frame.items.reserve(source.size());
        const size_t previously = std::min(stamps.size(), frame.count);
        // Most frames keep the same slots. Index by stamp only after an insertion,
        // cull or reordering displaces the first surviving child.
        unordered_map<uint64_t, size_t> displaced;
        if (source.size() > stamps.size()) stamps.resize(source.size());
        float compareWidth = width;
        string compareScope;
        if (content) {
            auto [pos, limit] = placement::limits(offset, bottom, view.y + view.h);
            offset = pos;
            if (limit) {
                frame.panes.push_back({body, view, int(pos), int(limit), lineStep});
                frame.panes.back().batch_wheel = true;
            }
        }
        unordered_map<string, Panel> panels;
        auto lookup = [&](const string &id) -> std::optional<Rect> {
            for (auto &n : source)
                if (n.item.id == id) {
                    Rect r = shift.place(n.item);
                    if (!n.panel.empty()) {
                        auto p = panels.find(n.panel);
                        if (p == panels.end()) return {};
                        r.x += p->second.dx;
                        r.y += p->second.dy;
                    } else if (!fixed(n))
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
            Rect r = shift.place(i);
            if (n.scrollClip && !shift.pane.empty() && i.pane == shift.pane) {
                auto crop = *n.scrollClip;
                (shift.horizontal ? crop.x : crop.y) -= shift.position;
                clip = crop.intersect(shift.viewport);
            }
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
                if (p.id == shift.pane) p.offset = shift.position;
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
                if (k < previously && stamps[k] && stamps[k] != stamp && displaced.empty()) {
                    displaced.reserve(previously - k);
                    for (size_t j = k; j < previously; ++j)
                        if (stamps[j]) displaced.emplace(stamps[j], j);
                }
                size_t sourceSlot = k;
                if (stamp && !displaced.empty()) {
                    auto at = displaced.find(stamp);
                    sourceSlot = at != displaced.end() ? at->second : previously;
                }
                if (stamp && sourceSlot < previously && (sourceSlot != k || stamps[k] == stamp)) {
                    frame.items.emplace_back(std::move(frame.old[sourceSlot]));
                    ++kept;
                } else
                    frame.items.emplace_back(i);
                stamps[k] = stamp;
                Item &item = frame.items.back();
                if (!fullProjection && !n.hoverText.is_null()) {
                    const auto at = n.hoverText.find(hovered);
                    const string &text = at == n.hoverText.end() ? i.lines.front().text : str(*at);
                    if (item.lines.front().text != text) {
                        item.lines.front().text = text;
                        item.lines.front().paint.reset();
                    }
                }
                bool hot = i.id == hovered || (!hoverGroup.empty() && n.hoverGroup == hoverGroup);
                if (n.hoverFill != -2) item.fill = hot ? n.hoverFill : i.fill;
                if (n.hoverInk != -2) {
                    int ink = hot ? n.hoverInk : i.ink;
                    if (item.ink != ink) {
                        item.ink = ink;
                        for (auto &line : item.lines) line.paint.reset();
                    }
                }
                move_item(item, r.x - item.x, r.y - item.y, r.w - item.w);
                item.w = r.w;
                item.h = r.h;
                item.clip = clip;
                // The same retained child can acquire a scroll owner on resize.
                if (item.pane != i.pane) item.pane = i.pane;
                if (i.id == "catalog/divider") compareWidth = r.w;
            }
            if (foil_input::binds(i.enabled, i.action, i.observe_hover || i.interaction == "hover", pane, modal, i.modal, i.interaction == dismiss)) {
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
        if (op == "ready") {
            models.poll();
            if (!observerPage.empty() && meta.at("page") == observerPage && seenReport != models.sequence) {
                seenReport = models.sequence;
                dispatch("memory", std::to_string((ns() - start) / 1000000), models.latest);
            }
            if (mounted && meta.at("page") == meshPage)
                dispatch("geometry", meshKey, mounted->send());
            return;
        }
        if (!hovered.empty() && (op == "scroll" || op == "key" || op == "activate"))
            for (const auto &n : model())
                if (n.hoverText.contains(hovered)) {
                    hovered.clear();
                    break;
                }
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
            auto time = std::to_string(e.value("timeMs", (ns() - start + 500000) / 1000000));
            if (auto motion = e.find("edgeMotion"); motion != e.end()) {
                const auto &m = *motion;
                auto target = bindings.find(m.at("id").get<string>());
                if (target != bindings.end()) {
                    if (fullProjection) handle(m);
                    else time += "|" + std::to_string(std::max(0L, std::lround(coord(m, "x"))));
                }
            }
            dispatch(op, "", time);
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
        if (op == "hover" && !e.at("inside").get<bool>() && id == hovered) hovered.clear();
        auto at = bindings.find(id);
        if (at == bindings.end()) return;
        const Binding &bind = at->second;
        if (op == "scroll") {
            const int pos = integer(e.at("offset"));
            for (const Node &n : model())
                if (!fullProjection && n.pane.id == id && n.preparedFrom >= 0 && pos >= n.preparedFrom && pos <= n.preparedTo &&
                    (shift.pane.empty() || shift.pane == id)) {
                    shift = {id, bind.id, pos, pos - n.pane.offset, n.pane.horizontal, n.box()};
                    return;
                }
        }
        if (op == "hover") {
            if (e.at("inside").get<bool>()) hovered = id;
            for (const Node &n : model())
                if (!fullProjection && n.hoverText.contains(id)) return;
        }
        if (op == "input") {
            if (bind.detailed && e.contains("editBegin") && e.contains("editEnd")) {
                op = "input-detail";
                value = e.dump();
            } else {
                if (!fullProjection && bind.inputPatch && !pending && shift.pane.empty()) op = "input-patch";
                value = e.at("value");
            }
        } else if (op == "key") {
            value = e.at("key");
            if (e.value("shift", false) && !value.starts_with("Shift+")) value = "Shift+" + value;
        } else if (op == "hover" || op == "focus") {
            for (auto &n : model())
                if (n.item.id == id) {
                    if (op == "focus" && !n.item.notify_tab_focus) return;
                    if (op == "hover" && !n.item.observe_hover && n.item.interaction != "hover") return;
                    if (op == "hover" && n.paintOnlyHover) return;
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
        // Check only the captured binding, including any projected group suffix.
        string capture, previous;
        if (e.contains("captureFor")) {
            capture = str(e.at("captureFor"));
            e.erase("captureFor");
            if (auto at = bindings.find(capture); at != bindings.end()) previous = at->second.id;
        }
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
        bool moving = !fullProjection && preview.advance(e);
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
        if (!capture.empty()) {
            const auto at = bindings.find(capture);
            out["sameBinding"] = at != bindings.end() && at->second.id == previous;
        }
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
        effects(vm, e, out, token);
        return out;
    }
};

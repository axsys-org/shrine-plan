using goo_scene::Command;
using goo_scene::Surface;

bool on_screen(const Surface &s, const Item &i) {
    if (i.id.empty() || (s.modal && !i.modal && i.interaction != "dismiss"))
        return false;
    auto r = Rect{i.x, i.y, i.w, i.h}.intersect({0, 0, float(s.width), float(s.height)});
    if (i.clip) r = r.intersect(*i.clip);
    return r.w > 0 && r.h > 0;
}
bool visible(const Surface &s, const Item &i) {
    return (i.action || i.editable()) && on_screen(s, i);
}
string facts(const Surface &s, const Item &i, unsigned count, const string &domain) {
    require(i.kind.find_first_of("\t\n") == string::npos, "Invalid control kind");
    string out = std::to_string(count) + "\t" + i.kind + "\tnative";
    if (i.read_only) out += " readOnly";
    if (i.masked || i.sensitive) out += " sensitive";
    if (!i.enabled || !i.action || (s.locked && (i.editable() || i.boolean_input() || i.kind == "slider")))
        out += " disabled";
    if (i.interaction == "dismiss") out += " dismiss";
    if (i.interaction == "drag") out += " drag";
    if (!domain.empty()) out += " " + domain;
    if (i.editable()) out += " editable";
    if (i.id == s.focus) out += s.composing ? " composing" : " focused";
    return out;
}
struct Live : Peer {
    const Gallery *gallery;
    string value;
    Live(PinSession *vm, const Gallery *gallery, const string &url, string entry, string pin, Uint32 wake)
        : Peer(vm, url, entry, pin, wake, gallery ? gallery->profile.get() : nullptr), gallery(gallery) {}
    Json policy(const Surface &s, const string &source, const string &caller = "", const string &rev = "",
                const string &id = "", const string &op = "", const string &payload = "") const {
        string version = std::to_string(s.revision);
        if (entry == "goo_stage/program")
            return project(stage(vm, source, "@surface", session, version, caller, rev, id, op, payload));
        return project(step(vm, 0, "@surface", source,
                            {{"session", session},
                             {"revision", version},
                             {"caller", caller},
                             {"rev", rev},
                             {"id", id},
                             {"op", op},
                             {"payload", payload}},
                            0, 0, 0, false)
                           .raw);
    }
    // Inspect the rooted paint row only on request. Never borrow across policy().
    struct Annotation {
        string domain;
        Json parts;
    };
    unordered_map<string, Annotation> annotations(const Surface &s, bool parts) const {
        unordered_map<string, Annotation> out;
        if (entry != "goo_stage/program") return out;
        unordered_map<string, bool> shown;
        if (parts)
            for (size_t i = 0; i < s.count; ++i)
                if (on_screen(s, s.items[i])) shown.emplace(s.items[i].id, true);
        Value row = goo_previous(vm);
        for (unsigned k = 0; k < goo_count(row); ++k) {
            Borrow node{goo_at(row, k)};
            auto domain = node.value("inputType", "");
            if (domain == "bool" || domain == "nat") out[node.value("id", "")].domain = domain;
            if (!parts || !node.contains("partOf")) continue;
            auto id = node.value("id", "");
            if (shown.contains(id))
                out[node.value("partOf", "")].parts.push_back({{"id", id}, {"name", node.value("part", "")}});
        }
        return out;
    }
    Json describe(const Surface &s) const {
        auto info = annotations(s, true);
        unordered_map<string, unsigned> counts, shapes;
        for (size_t i = 0; i < s.count; i++)
            if (visible(s, s.items[i])) counts[s.items[i].id]++;
        string source;
        vector<std::pair<size_t, unsigned>> controls;
        for (size_t k = 0; k < s.count; k++) {
            auto &i = s.items[k];
            if (!visible(s, i)) continue;
            string form = facts(s, i, counts.at(i.id), info[i.id].domain);
            auto [it, first] = shapes.emplace(form, shapes.size());
            if (first) {
                if (!source.empty()) source += '\n';
                source += form;
            }
            controls.emplace_back(k, it->second);
        }
        auto grants = policy(s, source);
        Json nodes = Json::array();
        string focus;
        for (auto [k, shape] : controls) {
            auto &i = s.items[k];
            auto c = grants.at(shape);
            string name = i.accessible_name.empty() ? i.label : i.accessible_name;
            if (name.empty() || ((i.sensitive || i.masked) && name == i.value)) name = i.id;
            c.update({{"id", i.id},
                      {"label", name},
                      {"role", i.kind},
                      {"bounds", {{"x", i.x}, {"y", i.y}, {"w", i.w}, {"h", i.h}}}});
            if (i.id == s.focus) focus = i.id;
            for (auto &field : c.at("fields")) {
                if (field == "value") c["value"] = i.value;
                if (field == "anchor" && i.id == s.focus && i.editable()) c["anchor"] = s.anchor;
                if (field == "caret" && i.id == s.focus && i.editable()) c["caret"] = s.caret;
                if (field == "checked" && (i.boolean_input() || i.kind == "radio")) c["checked"] = i.value == "true";
                if (field == "expanded") c["expanded"] = i.expanded;
                if (field == "maximum" && i.maximum) c["maximum"] = i.maximum;
                if (field == "minimum" && i.maximum) c["minimum"] = 0;
            }
            c.erase("fields");
            auto &parts = info.at(i.id).parts;
            if (!parts.empty() && !c.at("sensitive").get<bool>()) c["parts"] = parts;
            for (auto &a : c["actions"])
                a["ticket"] = {{"session", session}, {"revision", s.revision}, {"id", i.id}, {"op", a.at("op")}};
            nodes.push_back(std::move(c));
        }
        return {{"session", session}, {"entry", entry},     {"pin", pin},     {"revision", s.revision},
                {"width", s.width},   {"height", s.height}, {"focus", focus}, {"controls", std::move(nodes)}};
    }
    Json answer(const Surface &s, Command &cmd, const Json &request, const Json &args) {
        if (request.at("method") == "describe") {
            auto doc = describe(s);
            if (gallery && gallery->story == "catalog")
                doc["devices"] = project(stage(vm, gallery->token, "project", "devices", "", gallery->deviceSample()));
            if (gallery) {
                doc["providers"] = gallery->providers;
                doc["capabilities"] = gallery->capabilities;
            }
            if (gallery && !gallery->fullProjection) {
                doc["dependencies"] = project(stage(vm, gallery->token, "@dependencies", "", "", "", "", "", "", "inspect"));
                doc["projection"] = project(stage(vm, gallery->token, "@dependencies", "", "", "", "", "", "", "projection"));
            }
            if (gallery && gallery->mounted && gallery->meta.at("page") == gallery->meshPage)
                if (Value value = gallery->mounted->inspect())
                    for (auto &node : project(value)) doc["dependencies"].push_back(std::move(node));
            return doc;
        }
        if (request.at("method") != "invoke" || args.empty() || args.size() > 2) return {{"status", 400}};
        auto &ticket = args.at(0);
        if (!ticket.contains("revision") || !ticket.at("revision").is_number_unsigned()) return {{"status", 409}};
        string id = ticket.at("id"), op = ticket.at("op"), caller = ticket.at("session"),
               rev = ticket.at("revision").dump();
        if (caller.find('\0') != string::npos) return {{"status", 409}};
        if (id.find('\0') != string::npos || op.find('\0') != string::npos) return {{"status", 403}};
        unsigned count = 0;
        size_t index = 0;
        for (size_t i = 0; i < s.count; i++)
            if (s.items[i].id == id && visible(s, s.items[i])) {
                ++count;
                index = i;
            }
        value.clear();
        string payload = "none";
        if (args.size() == 2 && !args.at(1).is_null()) {
            if (!args.at(1).is_string())
                payload = "invalid";
            else {
                value = args.at(1);
                payload = value.find('\0') != string::npos ? "invalid" : value.empty() ? "empty" : "str";
            }
        }
        auto domain = annotations(s, false)[id].domain;
        if (op == "input" && !domain.empty() && (payload == "empty" || payload == "str"))
            payload = value.size() <= 16 ? "=" + value : "invalid";
        int code = policy(s, count ? facts(s, s.items[index], count, domain) : "", caller, rev, id, op, payload);
        if (code != 200) return {{"ok", false}, {"status", code}};
        auto &item = s.items[index];
        if (item.kind == "slider" && op == "input" && !value.empty() &&
            (value.size() > 5 || value.find_first_not_of("0123456789") != string::npos ||
             std::stoi(value) > item.maximum))
            return {{"status", 400}};
        if (item.editable() && (op == "input" || op == "replace")) {
            size_t remaining =
                op == "input" ? 0 : item.value.size() - (std::max(s.anchor, s.caret) - std::min(s.anchor, s.caret));
            if ((!item.multiline() && value.find_first_of("\r\n") != string::npos) ||
                (!item.stream_edits && remaining + value.size() > 65536))
                return {{"status", 400}};
        }
        Command::Operation operation = op == "focus"      ? Command::Focus
                                       : op == "activate" ? Command::Activate
                                       : op == "replace"  ? Command::Replace
                                       : op == "input"    ? Command::Input
                                       : op == "dismiss"  ? Command::Dismiss
                                                          : Command::None;
        if (operation == Command::None) return {{"status", 403}};
        cmd = {operation, index, value.c_str()};
        return nullptr;
    }
    bool take(const Surface &s, Command &cmd) {
        return Peer::take([&](const Json &request, const Json &args) { return answer(s, cmd, request, args); });
    }
};

struct Window {
    Plan vm{goo_create()};
    std::unique_ptr<Models> local;
    std::unique_ptr<Host> workspace;
    std::unique_ptr<Gallery> gallery;
    std::unique_ptr<Live> live;
    Window(Uint32 wake, const char *route, Models *shared) {
        bool catalog = !env("GOO_STORY").empty();
        string entry = catalog ? "goo_stage/program" : "goo_stage/workspace";
        string pin = open_pin(vm.get(), env("GOO_WORKSPACE_PIN"), entry);
        if (!shared) local = std::make_unique<Models>(true);
        if (catalog) {
            gallery = std::make_unique<Gallery>(vm.get(), route, shared ? *shared : *local);
        } else
            workspace = std::make_unique<Host>(vm.get(), shared ? *shared : *local);
        if (wake) live = std::make_unique<Live>(vm.get(), gallery.get(), env("PETAFAB_LIVE"), entry, pin, wake);
    }
};

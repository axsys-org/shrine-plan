// Lower the published slot program once. Only a template whose entire paint
// contract can be represented here may discard its original provider data.
struct IndexedRows {
    struct Format {
        uint64_t add = 0;
        string prefix, suffix, value;
        void apply(unsigned index) { value = prefix + std::to_string(index + add) + suffix; }
    };
    struct Node {
        Item prototype;
        unsigned name = 0, label = 0, value = 0;
        bool stretch = false, bound = false;
    };
    vector<Format> formats;
    vector<unsigned> dynamic;
    vector<Node> nodes;

    static bool has_slot(const Json &j) {
        if (!j.is_structured()) return false;
        if (j.is_object() && j.contains("$slot")) return true;
        return std::any_of(j.begin(), j.end(), has_slot);
    }

    bool compile(const Recipe &recipe, const Assets &assets, const string &pane) {
        const Json &row = recipe.shape;
        const auto &ops = recipe.ops;
        auto slot = [](const Json &v) -> unsigned {
            return v.is_object() && v.size() == 1 && v.contains("$slot") ? integer(v.at("$slot")) : 0;
        };
        auto matches = [&](const Json &v, const char *kind) {
            unsigned k = slot(v);
            return k && ops.at(k - 1).at(0) == kind;
        };
        if (!matches(row.at("index"), "index") || !matches(row.at("top"), "top") ||
            !matches(row.at("key"), "formatIndex"))
            return false;
        auto &display = row.at("display");
        auto &raw = display.at("nodes");
        auto &inputs = row.at("inputs");
        if (!raw.is_array() || raw.empty() || !inputs.is_array() || raw.at(0).at("id") != row.at("key")) return false;
        Json context = display.at("context");
        if (!matches(context.at("width"), "width") || has_slot(display.at("profile"))) return false;
        context["width"] = 1;
        assets.check_profile(display.at("profile"));
        require(display.at("coordinates") == "absolute-css-px" &&
                    context == Json{{"width", 1}, {"textScale", 1}, {"direction", "ltr"}},
                "Wrong indexed display context");

        // Zero means the literal already held by the prototype.
        formats.resize(ops.size() + 1);
        for (unsigned i = 0; i < ops.size(); ++i) {
            auto &op = ops.at(i);
            if (op.at(0) == "formatIndex") {
                formats[i + 1] = {op.at(1).get<uint64_t>(), str(op.at(2)), str(op.at(3)), {}};
                dynamic.push_back(i + 1);
            }
        }
        unsigned bound = 0;
        for (const auto &source : raw) {
            auto &node = nodes.emplace_back();
            auto &id = source.at("id");
            node.bound = std::find(inputs.begin(), inputs.end(), id) != inputs.end();
            if (node.bound) ++bound;
            Json n = source;
            auto string_slot = [&](Json &v, unsigned &index) {
                if (v.is_string()) return true;
                if (!matches(v, "formatIndex")) return false;
                index = slot(v);
                v = "";
                return true;
            };
            auto &sem = n.at("semantics");
            if (!string_slot(n.at("id"), node.name) || !string_slot(sem.at("label"), node.label)) return false;
            if (n.at("kind") == "input" && sem.at("role") == "textbox" && !string_slot(sem.at("value"), node.value))
                return false;
            auto &width = n.at("box").at("width");
            if (matches(width, "width")) {
                node.stretch = true;
                width = 1;
            }
            // These source fields never feed prepared paint or input.
            for (auto key : {"config", "textRuns", "payload"})
                n.erase(key);
            if (has_slot(n)) return false;
            node.prototype = assets.item(n, str(n.at("id")), node.bound);
            node.prototype.pane = pane;
            // Two different slots may produce the same id at runtime. Let the
            // general binder check identities that cannot be proven here.
            if (node.bound != (node.prototype.kind == "input") || node.prototype.kind == "button") return false;
        }
        return bound == inputs.size();
    }
    Page build(unsigned first, unsigned end, unsigned width) {
        require(width <= 1000000, "Invalid indexed row width");
        Page page;
        page.items.reserve((end - first) * nodes.size());
        page.keys.reserve(end - first);
        page.fields.reserve((end - first) * nodes.size());
        for (unsigned i = first; i < end; ++i) {
            for (unsigned k : dynamic)
                formats[k].apply(i);
            auto &key = formats[nodes.front().name].value;
            page.keys.push_back(key);
            auto &pane = nodes.front().prototype.pane;
            string prefix = pane + "/" + std::to_string(key.size()) + "/" + key;
            std::set<string> seen;
            for (auto &node : nodes) {
                auto &name = node.name ? formats[node.name].value : node.prototype.id;
                if (nodes.size() > 1) require(seen.insert(name).second, "Ambiguous row node");
                auto &entry = page.items.emplace_back(node.prototype, i, node.bound);
                auto &item = entry.body;
                item.id = prefix + name;
                if (node.stretch) item.w = width;
                if (node.label) item.label = formats[node.label].value;
                if (node.value) item.value = formats[node.value].value;
                if (node.bound) page.fields.emplace(item.id, page.items.size() - 1);
            }
        }
        return page;
    }
};

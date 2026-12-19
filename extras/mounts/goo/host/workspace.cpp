// Device and I/O side of goo_host. The evaluator runs on the renderer's
// calling thread. Events and results stay in memory, including draft batches.
#include "scene_items.hpp"
#include "curve_path.hpp"
#include "sculpt/mesh.hpp"
#include "peer.hpp"
#include <array>
#include <algorithm>
#include <ctime>
#include <libxml/HTMLparser.h>
#include <libxml/xpath.h>
#include <openssl/evp.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <stop_token>
#include <unordered_map>
#include <unistd.h>

using Json = nlohmann::json;
using std::string;
using std::unordered_map;
using std::vector;
namespace fs = std::filesystem;
using goo_scene::Item;
using goo_scene::Rect;
using goo_scene::ScrollPane;

namespace {
using namespace goo_plan;
string env(const char *key) {
    const char *p = getenv(key);
    return p ? p : "";
}
string driver_directory() { return fs::path(env("GOO_WINDOW_DRIVER")).parent_path().string(); }
uint64_t ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
string read_file(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "Cannot open " + path.string());
    return {std::istreambuf_iterator<char>(file), {}};
}
string digest(const string &input) {
    unsigned char hash[32];
    require(EVP_Digest(input.data(), input.size(), hash, nullptr, EVP_sha256(), nullptr) == 1, "SHA256 failed");
    return hex(hash, 32);
}
const string &str(const Json &j) {
    return j.get_ref<const string &>();
}
void push(PinSession *vm, const string &text) {
    require(text.find('\0') == string::npos, "NUL in a Foil text value");
    goo_str(vm, text.data(), text.size());
}
void push_doc(PinSession *vm, const Json &j, unsigned depth = 0) {
    require(depth < 64, "Workspace value nested too deeply");
    unsigned tag = Null;
    if (j.is_null())
        goo_nat(vm, 0);
    else if (j.is_boolean()) {
        tag = Boolean;
        goo_nat(vm, j.get<bool>());
    } else if (j.is_string()) {
        tag = String;
        push(vm, str(j));
    } else if (j.is_number()) {
        require(j >= 0 && j <= 9007199254740991LL && floor(j.get<double>()) == j.get<double>(),
                "Invalid record integer");
        goo_nat(vm, 0);
        goo_nat(vm, j.get<uint64_t>());
        goo_wrap(vm, Number, 2);
        return;
    } else {
        tag = j.is_array() ? Array : Object;
        for (auto i = j.begin(); i != j.end(); ++i) {
            if (tag == Object) push(vm, i.key());
            push_doc(vm, *i, depth + 1);
            if (tag == Object) goo_wrap(vm, 0, 2);
        }
        goo_wrap(vm, 0, j.size());
    }
    goo_wrap(vm, tag, 1);
}
#include "borrow.hpp"

template <class Emit>
Borrow command(PinSession *vm, unsigned slot, const string &op, const string &key, Emit emit, unsigned x = 0,
               unsigned y = 0, unsigned z = 0, bool commit = true) {
    goo_begin(vm, slot);
    try {
        push(vm, op);
        push(vm, key);
        emit();
    } catch (...) {
        goo_cancel(vm);
        throw;
    }
    goo_nat(vm, x);
    goo_nat(vm, y);
    goo_nat(vm, z);
    Value result = goo_run(vm);
    if (!result) throw std::runtime_error(goo_error(vm));
    if (commit) goo_commit(vm, slot);
    return {result};
}
Borrow step(PinSession *vm, unsigned slot, const string &op, const string &key = "", const Json &doc = nullptr, unsigned x = 0,
            unsigned y = 0, unsigned z = 0, bool commit = true) {
    return command(vm, slot, op, key, [&] { push_doc(vm, doc); }, x, y, z, commit);
}
string open_pin(PinSession *vm, const fs::path &path, const string &entry = "goo_stage/workspace") {
    if (entry == "goo_stage/program" && path.extension() == ".p6") {
        const string root = GOO_GALLERY_ROOT;
        unsigned char hash[32], program[32];
        for (unsigned i = 0; i < 32; ++i)
            hash[i] = std::stoul(root.substr(i * 2, 2), nullptr, 16);
        const string bytes = read_file(path);
        if (goo_gallery_open(vm, (const unsigned char *)bytes.data(), bytes.size(), hash, program))
            throw std::runtime_error(string("Cannot load gallery: ") + goo_error(vm));
        return hex(program, 32);
    }
    Json pin = Json::parse(read_file(path));
    string root = pin.at("root"), bundle = pin.at("bundle");
    require(pin.at("entry") == entry && pin.at("format") == "enki-silo-bundle-v1" && root.size() == 64 &&
                !bundle.empty() && bundle.size() % 4 == 0,
            "Expected a compiled Goo host pin");
    unsigned char hash[32];
    for (unsigned i = 0; i < 32; i++)
        hash[i] = std::stoul(root.substr(i * 2, 2), nullptr, 16);
    vector<unsigned char> bytes(bundle.size());
    int n = EVP_DecodeBlock(bytes.data(), (const unsigned char *)bundle.data(), bundle.size());
    require(n > 0, "Invalid host bundle");
    for (auto i = bundle.rbegin(); i != bundle.rend() && *i == '='; ++i)
        n--;
    bool workspace = entry == "goo_stage/workspace";
    if (workspace)
        require(root == GOO_WORKSPACE_ROOT, "Workspace pin and driver must come from the same build");
    auto open = workspace ? goo_workspace_open : goo_open;
    if (n <= 0 || open(vm, bytes.data(), n, hash))
        throw std::runtime_error(string("Cannot load Goo host pin: ") + goo_error(vm));
    return root;
}

#include "frame.hpp"

// One outstanding transfer per consumer. The port owns its immutable
// response through delivery. Only copied bytes cross to the event thread.
struct Http {
    GooRuntime *runtime;
    Uint32 wake;
    bool pending = false;
    std::atomic<bool> ready{false};
    unsigned status = 0;
    string body;
    std::unique_ptr<GooActor, decltype(&goo_actor_detach)> actor{nullptr, goo_actor_detach};
    Http(GooRuntime *runtime, Uint32 wake) : runtime(runtime), wake(wake) {}
    void notify() {
        ready.store(true, std::memory_order_release);
        SDL_Event event{};
        event.type = wake;
        SDL_PushEvent(&event);
    }
    static string escape(const string &s) {
        char *p = curl_easy_escape(nullptr, s.data(), s.size());
        require(p, "Invalid query");
        string out = p;
        curl_free(p);
        return out;
    }
    void request(string url, const Json &args, bool post) {
        string data;
        for (auto it = args.begin(); it != args.end(); ++it) {
            if (!data.empty()) data += '&';
            data += escape(it.key()) + "=" + escape(it->is_string() ? str(*it) : std::to_string(integer(*it)));
        }
        if (!post && !data.empty()) url += "?" + data;
        require(!pending && url.find('\0') == string::npos, "Invalid workspace request");
        if (!actor)
            actor.reset(goo_actor_open(runtime, ("/io/workspace/" + new_id()).c_str(), this, nullptr));
        require(bool(actor), "Cannot attach HTTP service");
        pending = true;
        PinSession *input = goo_actor_begin(actor.get());
        push(input, post ? "POST" : "GET");
        push(input, url);
        push(input, post ? data : "");
        goo_actor_send(actor.get(), 3, [](void *ctx, Value reply) {
            auto &http = *static_cast<Http *>(ctx);
            http.status = goo_at(reply, 0);
            http.body = text(goo_at(reply, 1));
            http.notify();
        });
    }
    bool take() {
        if (!ready.exchange(false, std::memory_order_acquire)) return false;
        pending = false;
        return true;
    }
    void fetch(const string &base, const string &route, const Json &args) {
        require(route.starts_with("/") && !route.starts_with("//") && route.find_first_of("?#\\\r\n") == string::npos,
                "Invalid Goo route");
        request(base + route, args, route == "/goo/render");
    }
    Json entry() const {
        require(status == 200, "Could not open published workspace");
        if (body.find_first_not_of(" \t\r\n") != body.find('<')) {
            Json j = Json::parse(body);
            require(j.at("version") == 1, "Unsupported workspace entry");
            if (j.value("kind", "") != "fixed-pitch-pane") j["workspace"] = j.at("view");
            return j;
        }
        using Doc = std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)>;
        using Ctx = std::unique_ptr<xmlXPathContext, decltype(&xmlXPathFreeContext)>;
        using Obj = std::unique_ptr<xmlXPathObject, decltype(&xmlXPathFreeObject)>;
        Doc doc(htmlReadMemory(body.data(), body.size(), nullptr, "UTF-8",
                               HTML_PARSE_NONET | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING),
                xmlFreeDoc);
        require(bool(doc), "Invalid workspace page");
        Ctx ctx(xmlXPathNewContext(doc.get()), xmlXPathFreeContext);
        Obj hosts(xmlXPathEvalExpression(
                      BAD_CAST
                      "//*[contains(concat(' ',normalize-space(@class),' '),' goo-session ') and @data-workspace]",
                      ctx.get()),
                  xmlXPathFreeObject);
        require(hosts && hosts->nodesetval && hosts->nodesetval->nodeNr == 1, "Expected a single hosted Goo workspace");
        Json j;
        for (string k : {"target", "view", "workspace"}) {
            xmlChar *p = xmlGetProp(hosts->nodesetval->nodeTab[0], BAD_CAST("data-" + k).c_str());
            require(p, "Missing workspace entry attribute");
            j[k] = reinterpret_cast<char *>(p);
            xmlFree(p);
        }
        return j;
    }
};

bool enabled(const Json &b) {
    return b.value("enabled", true) && b.at("kind") != "none";
}
unsigned maximum(const Json &sem) {
    auto &bounds = sem.at("range");
    double max = bounds.at("maximum");
    require(bounds.at("minimum") == 0 && max >= 1 && max <= 65535 && floor(max) == max, "Invalid slider range");
    unsigned v = 0;
    for (char c : str(sem.at("value"))) {
        require(c >= '0' && c <= '9', "Invalid slider seed");
        v = v * 10 + c - '0';
        require(v <= max, "Slider value exceeds maximum");
    }
    require(bounds.at("value") == v, "Slider seed disagrees with its range");
    return unsigned(max);
}
struct Assets {
    Json profile;
    unordered_map<string, string> fonts;
    Assets() {
        fs::path dir = env("PETAFAB_FONT_DIR");
        profile = Json::parse(read_file(dir / "goo-profile.json"));
        for (auto &path : fs::directory_iterator(dir))
            if (path.path().extension() == ".ttf" && path.path().filename().string().starts_with("goo-"))
                fonts[digest(read_file(path.path()))] = path.path().stem();
    }
    void check_profile(const Json &p) const {
        for (auto k : {"id", "version", "revision"})
            require(profile.at(k) == p.at(k), "Goo profile mismatch");
    }
    void display(const Json &d, const Json &context) const {
        check_profile(d.at("profile"));
        require(d.at("context") == context && d.at("coordinates") == "absolute-css-px",
                "Wrong prepared display context");
    }
    // Keep the full geometry in the renderer. Only the contract and an
    // immutable display reference cross into PLAN when a record arrives.
    Json prepare(const Json &d, const Json &args, unsigned ref) const {
        auto &snap = d.at("snapshot");
        require(d.at("ok") && d.at("version") == 1 && snap.at("subject") == args.at("target"), "Wrong Goo subject");
        for (auto k : {"life", "target", "expected", "displayed", "publication"})
            require(!str(snap.at(k)).empty(), "Missing snapshot guard");
        for (auto k : {"view", "slot"})
            if (args.contains(k)) require(args.at(k) == d.at(k), "Unexpected Goo recipe");
        check_profile(d.at("profile"));
        Json context = {{"width", std::stoi(str(args.at("width")))}, {"textScale", 1}, {"direction", "ltr"}};
        require(d.at("context") == context, "Wrong render context");
        Json doc = {{"ref", ref}, {"view", d.at("view")}, {"snapshot", snap}, {"kind", d.at("kind")}};
        if (d.at("kind") == "pane") {
            doc["description"] = d.at("description");
            return doc;
        }
        auto &surface = d.at("display");
        display(surface, context);
        unordered_map<string, const Json *> nodes;
        std::set<string> keys, slots;
        for (auto &node : surface.at("nodes")) {
            auto &parent = node.at("parentId");
            require(parent.is_null() || nodes.contains(str(parent)), "Invalid parent order");
            require(nodes.emplace(str(node.at("id")), &node).second, "Duplicate node");
        }
        Json bindings = Json::array();
        for (auto &control : d.at("controls")) {
            auto &b = control.at("binding");
            string id = b.at("nodeId"), slot = b.at("slot");
            bool input = control.at("kind") == "input";
            string kind = input                  ? "input"
                          : control.at("invoke") ? (control.at("become") ? "invoke-and-become" : "invoke")
                                                 : (control.at("become") ? "become" : "none");
            require((input || control.at("kind") == "action") && b.at("version") == 1 && b.at("kind") == kind &&
                        id == str(control.at("id")) && b.at("route") == control.at("control") &&
                        b.at("slot") == control.at("slot") && b.at("captures") == control.at("captures") &&
                        b.at("presented") == nodes.contains(id) && keys.insert(id).second,
                    "Invalid prepared binding");
            if (!nodes.contains(id)) continue;
            auto &n = *nodes.at(id);
            require(n.at("kind") == (input ? "input" : "button"), "Control kind mismatch");
            Json bound = {{"id", id},
                          {"slot", slot},
                          {"kind", kind},
                          {"route", b.at("route")},
                          {"enabled", enabled(b)},
                          {"captures", !b.at("captures").empty()}};
            if (input) {
                auto &sem = n.at("semantics");
                require(!n.contains("editing") && !slot.empty() && slots.insert(slot).second,
                        "Ambiguous or structured input");
                bound["seed"] = sem.at("value");
                bound["maximum"] = std::to_string(sem.at("role") == "slider" ? maximum(sem) : 0);
                bound["boolean"] = (sem.at("role") == "checkbox" || sem.at("role") == "switch") ? "1" : "0";
            }
            bindings.push_back(std::move(bound));
        }
        for (auto &[id, node] : nodes)
            require(node->at("kind") != "input" || keys.contains(id), "Unbound input");
        doc["bindings"] = std::move(bindings);
        return doc;
    }
    Item item(const Json &n, const string &id, bool live) const {
        auto &p = n.at("paint");
        auto &box = n.at("box");
        auto &style = n.at("textStyle");
        auto &sem = n.at("semantics");
        string kind = n.at("kind");
        require(kind == "input" || kind == "button" || kind == "group" || kind == "text" || kind == "bar" ||
                    kind == "code",
                "Unsupported prepared node");
        require(p.at("version") == 1 && p.at("units") == "css-px" && p.at("colorSpace") == "srgb", "Unsupported paint");
        auto font = fonts.find(str(style.at("fontSHA256")));
        require(font != fonts.end(), "Pinned Goo font unavailable");
        Item i{};
        i.id = id;
        i.kind = kind;
        i.x = coord(box, "x");
        i.y = coord(box, "y");
        i.w = coord(box, "width");
        i.h = coord(box, "height");
        i.label = str(sem.at("label"));
        i.font = font->second;
        i.size = coord(style, "fontSize");
        i.spacing = coord(style, "letterSpacing");
        i.radius = coord(p.at("corners"), "radius", false);
        i.border = coord(p.at("border"), "width");
        i.fill = -1;
        i.enabled = true;
        i.sensitive = sem.value("sensitive", false) || sem.value("masked", false) || sem.value("password", false) ||
                      sem.value("secure", false);
        i.masked = i.sensitive;
        i.ink = pigment(p, "foreground", 0x273128);
        i.stroke = pigment(p.at("border"), "color");
        auto &bg = p.at("background");
        if (bg.at("kind") == "solid")
            i.fill = pigment(bg, "color");
        else if (bg.at("kind") == "linear-gradient") {
            auto &stops = bg.at("stops");
            require(bg.at("angleDegrees") == 90 && stops.size() == 2 && stops[0].at("offset") == stops[1].at("offset"),
                    "Unsupported gradient");
            i.fill = pigment(stops[0], "color");
            i.end_fill = pigment(stops[1], "color");
            i.fill_stop = std::clamp(stops[0].at("offset").get<double>(), 0., 1.);
        } else
            require(bg.at("kind") == "none", "Unsupported background");
        auto add = [&](const Json &run) {
            require(!run.contains("resolved") || run.at("resolved").empty(), "Unsupported styled run");
            i.lines.push_back(
                {str(run.at("text")), coord(run, "textX"), coord(run, "baseline"), coord(run.at("box"), "width"), {}});
        };
        for (auto &line : n.at("lines")) {
            if (!line.contains("runs") || line.at("runs").empty())
                add(line);
            else
                for (auto &run : line.at("runs"))
                    add(run);
        }
        if (kind == "button" || kind == "input") i.enabled = i.action = live;
        if (kind == "input") {
            i.value = str(sem.at("value"));
            string role = sem.at("role");
            require(!sem.value("multiline", false) && !n.contains("editing"), "Unsupported editor");
            if (role == "slider") {
                i.kind = role;
                i.maximum = maximum(sem);
            } else if (role == "checkbox" || role == "switch") {
                require((i.value == "true" || i.value == "false" || (role == "checkbox" && i.value == "mixed")) &&
                            sem.at("checked") == (i.value == "true"),
                        "Boolean seed mismatch");
                i.kind = role;
            } else
                require(role == "textbox", "Unsupported input role");
        }
        return i;
    }
};
Json source_doc(const Json &data, const Json &args) {
    require(data.at("id") == args.at("target") && data.at("axis") == args.at("axis") &&
                data.at("topology") == (args.at("topology") == "" ? "children" : str(args.at("topology"))) &&
                !str(data.at("life")).empty() && data.at("bounded") == true,
            "Invalid Goo source");
    std::set<string> seen;
    Json members = Json::array();
    for (auto &m : data.at("members")) {
        require(m.at("source") == data.at("id") && m.at("sourceLife") == data.at("life") &&
                    m.at("axis") == data.at("axis") && m.at("type") == data.at("type") &&
                    seen.insert(str(m.at("key"))).second,
                "Invalid membership");
        members.push_back(
            {{"key", m.at("key")}, {"life", m.at("life")}, {"subject", m.at("subject")}, {"status", m.at("status")}});
    }
    return {{"life", data.at("life")}, {"members", std::move(members)}};
}

// Read a published provider while the layout is still rooted. Retain only
// the fields needed to open a recipe or issue a portable HTTP request.
struct Provider {
    string identity, revision, page, abi, pin;
    unsigned count, pitch, height, overscan, offset, version = 0;
    Json params = Json::object();
    Provider(const string &owner, Borrow spec) {
        count = spec["count"].natural();
        pitch = spec["pitch"].natural();
        height = spec["height"].natural();
        overscan = spec["overscan"].natural();
        offset = spec.contains("initialOffset") ? spec["initialOffset"].natural() : 0;
        revision = spec["revision"].get<string>();
        page = spec.value("page", "");
        auto id = spec["id"].get<string>();
        require(pitch && height && count <= 0x7fffffff / pitch && !revision.empty() && !id.empty(),
                "Invalid virtual geometry");
        if (spec.contains("params")) {
            auto args = spec["params"];
            require(args.is_object(), "Invalid page parameters");
            for (unsigned i = 0; i < args.size(); ++i) {
                auto pair = goo_at(args.payload(), i);
                string key = text(goo_at(pair, 0));
                require(key != "offset" && key != "width" && key != "height", "Invalid virtual page parameter");
                params[key] = Borrow{goo_at(pair, 1)}.get<string>();
            }
        }
        string parts;
        auto part = [&](const string &v) { parts += std::to_string(v.size()) + "/" + v; };
        part(owner);
        part(id);
        part(revision);
        if (spec.contains("localRecipe")) {
            auto recipe = spec["localRecipe"];
            version = recipe["version"].natural();
            abi = recipe["abi"].get<string>();
            pin = recipe["pin"].get<string>();
            part(std::to_string(version));
            part(abi);
            part(pin);
        }
        identity = "vp/" + digest(parts);
    }
};

// Own child processes until a result, cancellation or error. The job that
// borrows a pipe always finishes before its process is released.
struct StopProcess {
    void operator()(SDL_Process *p) const {
        if (!SDL_WaitProcess(p, false, nullptr)) SDL_KillProcess(p, true);
        SDL_DestroyProcess(p);
    }
};
using Process = std::unique_ptr<SDL_Process, StopProcess>;

// Installed recipes use the existing GPR1 binary pipe. Indexed templates need
// one discovery call at mount time. Their worker is closed before first paint.
struct Recipe {
    fs::path path;
    string pin;
    Process child;
    Json shape, ops;
    vector<vector<Json *>> slots;
    bool indexed = false;
    std::stop_token cancel;
    void receive(void *dest, size_t n) {
        auto *pipe = SDL_GetProcessOutput(child.get());
        auto until = ns() + 30000000000ULL;
        while (n) {
            require(!cancel.stop_requested() && ns() < until, "Recipe timed out");
            size_t k = SDL_ReadIO(pipe, dest, n);
            if (!k) {
                require(SDL_GetIOStatus(pipe) == SDL_IO_STATUS_NOT_READY, "Recipe stopped");
                SDL_Delay(1);
            }
            dest = static_cast<char *>(dest) + k;
            n -= k;
        }
    }
    void open() {
        const char *args[] = {path.c_str(), nullptr};
        child.reset(SDL_CreateProcess(args, true));
        require(bool(child), "Cannot run installed recipe");
        unsigned char header[37];
        receive(header, 37);
        require(!memcmp(header, "GPR1", 4) && hex(header + 4, 32) == pin && header[36] == 1, "Recipe pin mismatch");
    }
    Json call(unsigned count, unsigned width, unsigned height, unsigned offset) {
        uint32_t request[] = {count, width, height, offset}, length;
        require(SDL_WriteIO(SDL_GetProcessInput(child.get()), request, sizeof(request)) == sizeof(request), "Recipe write failed");
        receive(&length, 4);
        require(length && length <= 8 * 1024 * 1024, "Invalid recipe response");
        string body(length, '\0');
        receive(body.data(), length);
        return Json::parse(body);
    }
    void locate(Json &value) {
        if (value.is_object() && value.size() == 1 && value.contains("$slot")) {
            slots.at(integer(value.at("$slot")) - 1).push_back(&value);
        } else if (value.is_structured())
            for (auto &part : value)
                locate(part);
    }
    void locate(const Provider &desc) {
        const string &abi = desc.abi;
        if (desc.version != 1 || env("PETAFAB_RECIPE_DIR").empty() ||
            (abi != "goo-fixed-pitch-page-v1" && abi != "goo-fixed-pitch-template-v1"))
            return;
        const string &id = desc.pin;
        require(id.size() == 64 && id.find_first_not_of("0123456789abcdef") == string::npos, "Invalid recipe pin");
        path = fs::path(env("PETAFAB_RECIPE_DIR")) / id;
        if (!fs::is_regular_file(path)) return;
        pin = id;
    }
    void start(const Provider &desc) {
        open();
        if (desc.abi != "goo-fixed-pitch-template-v1") return;
        Json spec = call(0, 0, 0, 0);
        string body;
        unsigned count = integer(spec.at("slots"));
        require(count <= 65536, "Invalid template slot count");
        slots.resize(count);
        for (auto &fragment : spec.at("fragments"))
            body += fragment.is_string() ? str(fragment) : "{\"$slot\":" + std::to_string(integer(fragment)) + "}";
        shape = Json::parse(body);
        locate(shape);
        if (!spec.contains("indexed")) return;
        auto &idx = spec.at("indexed");
        if (idx.at("pitch") != desc.pitch || idx.at("overscan") != desc.overscan || idx.at("revision") != desc.revision)
            return;
        ops = idx.at("bindings");
        if (ops.size() != slots.size()) return;
        for (auto &op : ops) {
            if (op.size() == 1 && (op[0] == "index" || op[0] == "top" || op[0] == "width")) continue;
            if (op.size() == 4 && op[0] == "formatIndex" && op[1].is_number_unsigned() && op[2].is_string() &&
                op[3].is_string())
                continue;
            return;
        }
        indexed = true;
        child.reset();
    }
    const Json &bind(unsigned i, unsigned top, unsigned width, const Json *args) {
        require(!args || (args->is_array() && args->size() == slots.size()), "Wrong number of row bindings");
        for (unsigned k = 0; k < slots.size(); ++k) {
            Json value;
            if (args)
                value = args->at(k);
            else {
                auto &op = ops.at(k);
                if (op[0] == "formatIndex")
                    value = str(op[2]) + std::to_string(i + op[1].get<uint64_t>()) + str(op[3]);
                else
                    value = op[0] == "index" ? i : op[0] == "top" ? top : width;
            }
            for (Json *dest : slots[k])
                *dest = value;
        }
        return shape;
    }
};

// Workspace slot zero roots [state]. Borrow its editor only until the next Enki call.
Value editor(PinSession *vm) { return goo_at(goo_at(goo_previous(vm), 0), 0); }
// A nonempty mop node is [size, key, value, left, right]. Pane slots and
// row indices are small naturals, so the PLAN key is already an integer.
Value lower_bound_node(Value tree, unsigned key) {
    Value next = 0;
    while (goo_count(tree) == 5) {
        auto at = goo_at(tree, 1);
        if (at == key) return tree;
        if (at > key) next = tree;
        tree = goo_at(tree, key < at ? 3 : 4);
    }
    return next;
}
struct Page {
    struct Row {
        Item body;
        unsigned index;
        bool bound;
    };
    vector<Row> items;
    vector<string> keys;
    unordered_map<string, size_t> fields;
};
#include "indexed.hpp"
struct Pane {
    PinSession *vm;
    unsigned slot, offset;
    const Provider spec;
    const Assets &assets; // Host destroys its panes first.
    Http http;
    Recipe recipe;
    std::optional<IndexedRows> program;
    Page pages[4], *visible = nullptr;
    bool retired = false;
    // The Foil book owns pending page addresses and reply admission.
    enum ProviderKind : unsigned { Indexed, Remote, Local, Discovering } kind = Remote;
    enum Command : unsigned { Reuse, Build, Wait, Fetch, Decode, Install };
    unsigned shownFirst = 0, shownEnd = 0, shownWidth = 0, shownHeight = 0;
    Page staged;
    std::exception_ptr failure;
    bool waiting = false;
    uint64_t requestedAt = 0;
    // Foil sends one region at a time, unchanged until the worker signals ready.
    struct { unsigned width, height, source, first, end; } region;
    NativeFoot pagesFoot{http.runtime, "recipe", [this](std::stop_token stop) {
        recipe.cancel = stop;
        try {
            if (kind == Discovering) discover();
            else staged = load();
        } catch (...) { failure = std::current_exception(); }
        http.notify();
    }};
    void discover() {
        recipe.start(spec);
        if (!recipe.indexed) return;
        if (program.emplace().compile(recipe, assets, spec.identity)) {
            recipe.slots.clear();
            recipe.shape = nullptr;
            recipe.ops = nullptr;
        } else program.reset();
    }
    void launch() {
        require(pagesFoot.signal(), "Cannot launch page preparation");
    }
    Pane(PinSession *vm, unsigned slot, const Provider &spec, const Assets &assets, const Http &owner)
        : vm(vm), slot(slot), offset(spec.offset), spec(spec), assets(assets), http(owner.runtime, owner.wake) {
        recipe.locate(spec);
        if (!recipe.pin.empty()) {
            kind = Discovering;
            launch();
        }
    }
    ~Pane() { goo_release(vm, slot); }
    const Page::Row *field(const string &name) const {
        if (!visible || retired) return nullptr;
        auto it = visible->fields.find(name);
        if (it == visible->fields.end()) return nullptr;
        auto &item = visible->items.at(it->second);
        return item.index >= shownFirst && item.index < shownEnd ? &item : nullptr;
    }
    void retire() {
        step(vm, 0, "retire", "", nullptr, slot);
        retired = true;
    }
    Page load() {
        auto [width, height, scroll, first, end] = region;
        const auto &id = spec.identity;
        const auto count = spec.count, pitch = spec.pitch;
        Json data;
        if (!recipe.indexed) {
            data = recipe.pin.empty() ? Json::parse(std::exchange(http.body, {})) : recipe.call(count, width, height, scroll);
            require(data.at("revision") == spec.revision, "Virtual source replaced. Reopen the workspace.");
            require(data.at("version") == 1 && data.at("width") == width && data.at("height") == height &&
                        data.at("count") == count && data.at("offset") == scroll && data.at("pitch") == pitch &&
                        data.at("first") == first && data.at("end") == end && data.at("rows").size() == end - first,
                    "Unexpected page geometry");
        }
        Page page;
        Json context = {{"width", width}, {"textScale", 1}, {"direction", "ltr"}};
        page.items.reserve(end - first);
        page.keys.reserve(end - first);
        std::set<string> seen;
        for (unsigned i = first; i < end; ++i) {
            require(!recipe.cancel.stop_requested(), "Page preparation stopped");
            auto *args = recipe.indexed ? nullptr : &data.at("rows").at(i - first);
            auto &row = recipe.shape.is_null() ? *args : recipe.bind(i, i * pitch, width, args);
            string key = row.at("key");
            require(!key.empty() && seen.insert(key).second && row.at("index") == i && row.at("top") == i * pitch,
                    "Invalid row identity");
            page.keys.push_back(key);
            auto &display = row.at("display");
            assets.display(display, context);
            auto &nodes = display.at("nodes");
            require(nodes.at(0).at("id") == key, "Unkeyed virtual row");
            auto inputs = row.at("inputs").get<std::set<string>>();
            require(inputs.size() == row.at("inputs").size(), "Ambiguous input");
            std::set<string> ids;
            for (auto &node : nodes) {
                string name = node.at("id");
                require(ids.insert(name).second, "Ambiguous row node");
                bool bound = inputs.erase(name);
                string field = id + "/" + std::to_string(key.size()) + "/" + key + name;
                Item item = assets.item(node, field, bound);
                require(bound ? item.kind == "input" : (item.kind != "input" && item.kind != "button"),
                        "Unsupported virtual binding");
                item.pane = id;
                if (bound) page.fields.emplace(field, page.items.size());
                page.items.push_back({std::move(item), i, bound});
            }
            require(inputs.empty(), "Unknown virtual field");
        }
        return page;
    }
    unsigned draw(const string &base, Frame &frame, Json *rows, std::ofstream &report,
                  const string &event, unsigned x, double y, unsigned width, unsigned available, unsigned scroll) {
        require(!retired, "Virtual source replaced. Reopen the workspace.");
        const auto &id = spec.identity;
        const auto count = spec.count, pitch = spec.pitch;
        uint64_t start = report.is_open() ? ns() : 0;
        const bool ready = kind != Indexed && http.take();
        if (ready && kind == Discovering) kind = program ? Indexed : Local;
        goo_begin(vm, slot);
        for (auto n : {count, pitch, spec.overscan, spec.height, width, available, scroll, unsigned(kind), unsigned(ready)})
            goo_nat(vm, n);
        std::array<unsigned, 8> placement;
        require(goo_placement(vm, placement.data()), "Expected a Foil viewport command");
        auto [h, pos, first, end, limit, key, op, source] = placement;
        require(key < 4 && first <= end && end <= count && end - first <= 8192, "Invalid window");
        uint64_t provider = start ? ns() : 0;
        const bool hit = op == Reuse;
        // A superseded HTTP page can fail decoding without invalidating the
        // current one. A broken local recipe stream cannot be reused.
        if (ready && failure) {
            auto error = std::exchange(failure, nullptr);
            if (kind != Remote || op == Install) {
                retire();
                std::rethrow_exception(error);
            }
        }
        if (ready && op != Install) staged = {};
        if (ready && op != Decode) http.body.clear();
        switch (op) {
        case Build: pages[key] = program->build(first, end, width); break;
        case Install: pages[key] = std::move(staged); break;
        case Fetch: {
            Json args = spec.params;
            args.update({{"width", width}, {"height", h}, {"offset", source}});
            http.fetch(base, spec.page, args);
            break;
        }
        case Decode:
            if (kind == Remote && (http.status != 200 || http.body.empty())) {
                retire();
                throw std::runtime_error("Invalid page reply " + std::to_string(http.status));
            }
            region = {width, h, source, first, end};
            launch();
            break;
        }
        goo_commit(vm, slot);
        waiting = op == Wait || op == Fetch || op == Decode;
        offset = pos;
        frame.panes.push_back({id,
                               {float(x), float(y), float(width), float(h)},
                               int(pos),
                               int(limit),
                               int(std::max(1u, pitch / 2)),
                               0,
                               -1,
                               false,
                               true});
        if (!waiting) {
            visible = &pages[key];
            shownWidth = width;
            shownHeight = h;
        } else {
            // Preserve any overlapping rows, including live drafts, while a replacement page is in flight.
            if (!requestedAt) requestedAt = start;
            if (!visible || width != shownWidth || h != shownHeight || end <= shownFirst || first >= shownEnd) {
                visible = nullptr;
                return h;
            }
        }
        shownFirst = first;
        shownEnd = end;
        uint64_t cost = start && !hit ? ns() - (requestedAt ? requestedAt : provider) : 0;
        if (!waiting && requestedAt) {
            provider = requestedAt;
            requestedAt = 0;
        }
        if (rows && !waiting)
            for (unsigned i = first; i < end; i++)
                rows->push_back({{"index", i}, {"pane", id}, {"key", visible->keys.at(i - first)}, {"top", i * pitch}});
        frame.items.reserve(frame.items.size() + visible->items.size());
        // The provider emits rows in order. Skip every gap between edits
        // with one lower bound rather than a tree walk per visible input.
        auto pane = lower_bound_node(goo_at(editor(vm), 0), slot);
        auto drafts = pane && goo_at(pane, 1) == slot ? goo_at(pane, 2) : 0;
        auto row = lower_bound_node(drafts, first);
        for (const auto &record : visible->items) {
            if (waiting && (record.index < first || record.index >= end)) continue;
            float top = y + record.index * pitch - pos;
            Item &item = frame.items.emplace_back(record.body);
            item.clip = Rect{0, 0, float(width), float(pitch)};
            move_item(item, x, top);
            if (record.bound && row) {
                if (goo_at(row, 1) < record.index) row = lower_bound_node(drafts, record.index);
                if (!row || goo_at(row, 1) != record.index) continue;
                if (auto draft = goo_lookup(goo_at(row, 2), item.id.c_str(), UINT64_MAX))
                    item.value = text(goo_at(draft, 0));
            }
        }
        if (start && !waiting && (event == "viewport" || event == "scroll" || (event == "ready" && !hit))) {
            bool local = !recipe.pin.empty();
            Json stats = {{"transport", "in-process"},
                          {"replyBytes", 0},
                          {"event", event},
                          {"pane", id},
                          {"count", count},
                          {"first", first},
                          {"end", end},
                          {"mounted", end - first},
                          {"offset", pos},
                          {"cacheHit", bool(hit)},
                          {"pageSource", local ? "local-pin" : "eden"},
                          {"recipePin", recipe.pin},
                          {"prepareStartNs", start},
                          {"prepareNs", ns() - start},
                          {"providerStartNs", provider},
                          {"pageFetchNs", local ? 0 : cost},
                          {"localRecipeNs", local ? cost : 0},
                          {"foilCalls", int(local && !hit && !recipe.indexed)},
                          {"edenPageRequests", int(!local && !hit)}};
            report << stats.dump() << std::endl;
        }
        return h;
    }
};

struct Host {
    PinSession *vm;
    Http http;
    Assets assets;
    std::ofstream trace, report;
    struct Record {
        Json trace_bundle;
        double height = 0;
        vector<Item> nodes;
    };
    vector<Record> records;
    unordered_map<string, std::unique_ptr<Pane>> panes;
    std::set<string> mounted;
    unsigned width = 0, height = 0;
    struct Layout {
        enum Kind { Group, Status, Surface, Virtual } kind;
        unsigned cols = 0, count = 0, gap = 0, record = 0;
        string id, member;
        bool selected = false;
        unordered_map<string, string> fields;
        std::unique_ptr<Provider> provider;
        explicit Layout(Borrow op) {
            auto tag = op.at(0);
            if (tag == "group") {
                kind = Group;
                cols = op.at(1).natural();
                count = op.at(2).natural();
                gap = op.at(3).natural();
            } else if (tag == "status") {
                kind = Status;
                id = op.at(1).get<string>();
            } else if (tag == "surface") {
                kind = Surface;
                record = op.at(1).natural();
                id = op.at(2).get<string>();
                member = op.at(3).get<string>();
                selected = op.at(4).get<bool>();
                auto overrides = op.at(5);
                require(overrides.is_object(), "Invalid field values");
                for (unsigned i = 0; i < overrides.size(); ++i) {
                    auto pair = goo_at(overrides.payload(), i);
                    fields[text(goo_at(pair, 0))] = Borrow{goo_at(pair, 1)}.get<string>();
                }
            } else {
                require(tag == "virtual", "Invalid layout instruction");
                kind = Virtual;
                provider = std::make_unique<Provider>(op.at(1).get<string>(), op.at(2));
            }
        }
    };
    vector<Layout> plan;
    Json action, rows, surfaces;
    bool locked = false;
    string base, route, key, error;
    Json form;
    unsigned requests = 0;
    bool opening = true, saving = false;
    Host(PinSession *vm, Models &models)
        : vm(vm), http(models.session(driver_directory()), models.wake) {
        string url = env("GOO_WORKSPACE_URL");
        require(url.starts_with("https://") || url.starts_with("http://"), "Expected HTTP workspace URL");
        base = url.substr(0, url.find_first_of("/?#", url.find("://") + 3));
        http.request(url, nullptr, false);
        if (!env("GOO_WORKSPACE_TRACE").empty()) trace.open(env("GOO_WORKSPACE_TRACE"));
        if (!env("PETAFAB_PAGE_REPORT").empty()) report.open(env("PETAFAB_PAGE_REPORT"));
        require(!trace.fail() && !report.fail(), "Cannot open workspace report");
    }
    void resize() { drive(step(vm, 0, "resize", "", nullptr, width)); }
    void drive(Borrow effect) {
        auto op = effect.at(0);
        if (op == "error") {
            locked = effect.at(2).get<bool>();
            throw std::runtime_error(effect.at(1).get<string>());
        }
        if (op == "paint") {
            vector<Layout> next;
            next.reserve(effect.at(1).size());
            for (auto instruction : effect.at(1)) next.emplace_back(instruction);
            locked = effect.at(2).get<bool>();
            plan.swap(next);
            requests = 0;
            return;
        }
        if (op == "edited") return;
        require(++requests <= 4096, "Too many workspace requests");
        if (op == "fetch") {
            key = effect.at(1).get<string>();
            route = effect.at(2).get<string>();
            form = project(effect.at(3).raw);
            http.fetch(base, route, form);
        } else {
            require(op == "save", "Unknown Foil effect");
            form = project(effect.at(1).raw);
            http.request(base + "/goo/act", form, true);
            locked = saving = true;
        }
    }
    // Resume against the latest local state. Never keep a borrowed value
    // across the transfer or issue another save while its receipt is pending.
    void resume() {
        if (!http.take()) return;
        error.clear();
        if (opening) {
            step(vm, 0, "open", "", http.entry());
            http.body = string{};
            opening = false;
            resize();
            return;
        }
        string body = std::move(http.body);
        if (saving) {
            saving = false;
            auto receipt = Json::parse(body, nullptr, false);
            if (receipt.is_discarded()) receipt = nullptr;
            action = {{"form", form}, {"status", http.status}, {"receipt", receipt}};
            auto next = step(vm, 0, "receipt", "", http.status == 200 ? receipt : Json(nullptr), http.status);
            if (http.status == 200 && next.at(0) != "error") {
                records.clear();
                plan.clear();
                locked = false;
            }
            drive(next);
            return;
        }
        require(http.status == 200, "Goo " + route + " returned " + std::to_string(http.status));
        auto data = Json::parse(body);
        Json projection;
        if (route == "/goo/source")
            projection = source_doc(data, form);
        else {
            projection = assets.prepare(data, form, records.size());
            Record record;
            // Published panes carry a description and a null display.
            if (data.at("kind") != "pane") {
                record.height = data.at("display").at("height");
                std::set<string> live;
                for (auto &c : data.at("controls")) {
                    auto &b = c.at("binding");
                    if (b.at("presented") && enabled(b)) live.insert(str(b.at("nodeId")));
                }
                for (auto &node : data.at("display").at("nodes")) {
                    auto &name = str(node.at("id"));
                    record.nodes.push_back(assets.item(node, name, live.contains(name)));
                }
            }
            if (trace.is_open()) record.trace_bundle = std::move(data);
            records.push_back(std::move(record));
        }
        drive(step(vm, 0, "supply", key, projection));
    }
    Pane *owner(const string &key) const {
        if (!key.starts_with("vp/")) return nullptr;
        auto found = panes.find(key.substr(0, 67));
        return found == panes.end() || found->second->retired ? nullptr : found->second.get();
    }
    void focus(const string &key) {
        auto focused = goo_at(editor(vm), 3);
        if (key.starts_with("vp/") ? key == text(focused) : !focused) return;
        auto pane = owner(key);
        auto row = pane ? pane->field(key) : nullptr;
        step(vm, 0, "focus", key, row ? Json(row->body.value) : Json(nullptr),
             pane ? pane->slot : 0, row ? row->index : 0);
    }
    void edit(const Json &changes) {
        require(changes.is_object(), "Expected a draft batch");
        if (changes.empty()) return;
        // Supply only facts from the current page. Foil validates the entire
        // batch, including parked fields and form bindings, in one step.
        drive(command(vm, 0, "edit", "", [&] {
            for (auto &[key, value] : changes.items()) {
                push(vm, key);
                auto pane = owner(key);
                if (pane) {
                    auto row = pane->field(key);
                    push_doc(vm, pane->slot);
                    push_doc(vm, row ? row->index : 0);
                    push_doc(vm, row ? Json(row->body.value) : Json(nullptr));
                }
                push(vm, str(value));
                goo_wrap(vm, String, 1);
                if (pane) {
                    goo_wrap(vm, 0, 4);
                    goo_wrap(vm, Array, 1);
                }
                goo_wrap(vm, 0, 2);
            }
            goo_wrap(vm, 0, changes.size());
            goo_wrap(vm, Object, 1);
        }));
    }
    void status(Frame &frame, const string &message, double x, double y, unsigned w) {
        Item &i = frame.items.emplace_back();
        i.id = "status/" + std::to_string(frame.items.size() - 1);
        i.kind = "text";
        i.label = message;
        i.x = x;
        i.y = y;
        i.w = w;
        i.h = 28;
        i.font = "goo-Sans400";
        i.size = 14;
        i.ink = 0x526347;
        i.stroke = i.fill = -1;
        i.lines.push_back({message, i.x + 4, i.y + 19, -1, {}});
    }
    double draw(Frame &frame, const Json &event, unsigned &cursor, unsigned x, double y, unsigned w,
                unsigned depth = 0) {
        require(depth < 128, "Invalid layout nesting");
        auto &op = plan.at(cursor++);
        if (op.kind == Layout::Group) {
            unsigned cols = op.cols, count = op.count, gap = op.gap;
            double top = y;
            require(cols && (cols - 1) * gap < w, "Invalid split");
            unsigned space = w - (cols - 1) * gap;
            for (unsigned i = 0; i < count; i += cols) {
                double h = 0;
                unsigned left = x;
                for (unsigned j = 0; j < cols && i + j < count; j++) {
                    unsigned size = space / cols + (j < space % cols);
                    h = std::max(h, draw(frame, event, cursor, left, top, size, depth + 1));
                    left += size + gap;
                }
                top += h + gap;
            }
            return count ? top - y - gap : 0;
        }
        if (op.kind == Layout::Status) {
            status(frame, op.id, x, y, w);
            return 28;
        }
        if (op.kind == Layout::Virtual) {
            auto &id = op.provider->identity;
            require(mounted.insert(id).second, "Duplicate virtual pane");
            auto &ptr = panes[id];
            if (!ptr) {
                unsigned slot = 1;
                for (;; slot++) {
                    bool used = false;
                    for (auto &[k, p] : panes)
                        if (p && p->slot == slot) used = true;
                    if (!used) break;
                }
                ptr = std::make_unique<Pane>(vm, slot, *op.provider, assets, http);
            }
            unsigned scroll =
                event.value("type", "") == "scroll" && event.at("id") == id ? integer(event.at("offset")) : ptr->offset;
            return ptr->draw(base, frame, trace.is_open() ? &rows : nullptr, report, str(event.at("type")), x,
                             y, w, unsigned(std::max(0., height - y)), scroll);
        }
        auto &record = records.at(op.record);
        auto &owner = op.id;
        auto &member = op.member;
        bool selected = op.selected;
        double h = record.height;
        auto &items = frame.items;
        if (trace.is_open())
            surfaces.push_back(
                {{"kind", "surface"}, {"owner", owner}, {"bundle", record.trace_bundle}, {"selected", selected}});
        if (!member.empty()) {
            Item &i = items.emplace_back();
            i.id = member;
            i.kind = "member";
            i.action = i.enabled = true;
            i.x = x;
            i.y = y;
            i.w = w;
            i.h = h;
            i.radius = 4;
            i.border = selected ? 2 : 0;
            i.stroke = 0x628cf4;
            i.fill = selected ? 0xf0f7f7 : 0xffffff;
        }
        for (const auto &base : record.nodes) {
            Item &item = items.emplace_back(base);
            item.id = owner + ":" + base.id;
            move_item(item, x, y);
            if (auto field = op.fields.find(base.id); field != op.fields.end()) item.value = field->second;
        }
        return h;
    }

    Json event(const Json &e, Frame frame) {
        string kind = e.at("type");
        bool applied = false;
        if (kind != "ready") {
            action = nullptr;
            error.clear();
        }
        if (trace.is_open()) rows = surfaces = Json::array();
        Json meta = {{"draftBatchVersion", 1}, {"background", "#ffffff"}};
        try {
            if (e.contains("drafts")) {
                edit(e.at("drafts"));
                applied = true;
            }
            if (kind == "scroll" || kind == "viewport") focus(e.value("focus", ""));
            if (kind == "viewport") {
                unsigned w = integer(e.at("width")), h = integer(e.at("height"));
                require(w && h && w <= 100000 && h <= 100000, "Invalid viewport");
                width = std::max(25u, w) - 24;
                height = std::max(24u, h) - 24;
                if (opening) resume();
                else if (http.pending) step(vm, 0, "resize", "", nullptr, width);
                else resize();
            } else if (kind == "ready") {
                if (width) resume();
            } else if (kind == "activate") {
                require(!http.pending, "Workspace request in progress");
                drive(step(vm, 0, "activate", str(e.at("id")), new_id()));
            } else if (kind == "input")
                edit(Json{{str(e.at("id")), e.at("value")}});
            else
                require(kind == "scroll" && panes.contains(str(e.at("id"))), "Unknown workspace event or pane");
        } catch (const std::exception &exc) {
            error = exc.what();
        }
        if (plan.empty()) {
            require(http.pending, error.empty() ? "No prepared layout" : error);
            meta["pending"] = true;
            return meta;
        }
        // Refresh form projections after a draft or a refused activation.
        // Retrying a failed supply on every wake would schedule the same failed request forever.
        if (plan.size() > 1 && !http.pending && kind != "ready" &&
            (kind == "input" || !error.empty() || (kind == "scroll" && applied)))
            resize();
        mounted.clear();
        unsigned cursor = 0;
        double bottom = 12 + draw(frame, e, cursor, 12, 12, width);
        std::erase_if(panes, [&](auto &pair) {
            if (mounted.contains(pair.first)) return false;
            pair.second->retire();
            return true;
        });
        if (!error.empty()) {
            meta["error"] = error;
            status(frame, error.substr(0, 150), 12, bottom + 8, width);
        } else if (!action.is_null())
            status(frame, "Saved.", 12, bottom + 8, width);
        meta["draftsApplied"] = applied;
        meta["inputsLocked"] = locked;
        if (http.pending || std::any_of(panes.begin(), panes.end(), [](auto &entry) { return entry.second->waiting; }))
            meta["pending"] = true;
        else if (trace.is_open()) {
            Json snapshot = frame.trace(meta);
            snapshot["event"] = e;
            snapshot["surfaces"] = surfaces;
            snapshot["action"] = action;
            snapshot["virtualRows"] = rows;
            trace << snapshot.dump() << std::endl;
        }
        return meta;
    }
};

#include "gallery.hpp"
#include "surface.hpp"
} // namespace

extern "C" void *goo_application_open() {
    try { return new Models(); }
    catch (const std::exception &e) { SDL_Log("%s", e.what()); return nullptr; }
}
extern "C" void goo_application_close(void *app) { delete static_cast<Models*>(app); }
extern "C" void* goo_application_runtime(void* app) {
    try { return static_cast<Models*>(app)->session(driver_directory()); }
    catch (const std::exception& e) { SDL_Log("%s", e.what()); return nullptr; }
}
extern "C" Uint32 goo_application_memory_v2(void *app, void *context, petafab::MeshProbe read) {
    auto& models = *static_cast<Models*>(app);
    models.observe(context, read);
    return models.inspectionWake();
}
extern "C" void goo_application_sample(void *app) { static_cast<Models*>(app)->inspect(); }
extern "C" void *goo_window_attach(int version, size_t size, size_t itemSize, Uint32 wake, const char *route, void *app) {
    try {
        require(version == NLOHMANN_JSON_VERSION_MAJOR * 10000 + NLOHMANN_JSON_VERSION_MINOR * 100 +
                               NLOHMANN_JSON_VERSION_PATCH &&
                    size == sizeof(Json) && itemSize == sizeof(Item),
                "Rebuild the Petafab renderer and driver together");
        return new Window(wake, route, static_cast<Models*>(app));
    } catch (const std::exception &e) {
        std::cerr << "Opening Goo window: " << e.what() << '\n';
        return nullptr;
    }
}
extern "C" void *goo_window_open_at(int version, size_t size, size_t itemSize, Uint32 wake, const char *route) {
    return goo_window_attach(version, size, itemSize, wake, route, nullptr);
}
extern "C" void *goo_window_open(int version, size_t size, size_t itemSize, Uint32 wake) {
    return goo_window_open_at(version, size, itemSize, wake, nullptr);
}
extern "C" bool goo_window_step(Window *w, const Json *event, Json *out, vector<Item> *items, vector<ScrollPane> *panes,
                                Item *old, size_t count) {
    try {
        Frame frame{*items, *panes, old, count};
        static const bool trace = std::getenv("PETAFAB_MESH_TRACE");
        const auto begin = trace ? ns() : 0;
        *out = w->gallery ? w->gallery->event(*event, frame) : w->workspace->event(*event, frame);
        if (trace && w->gallery && w->gallery->mounted)
            fprintf(stderr, "gui op=%s id=%s begin=%llu end=%llu\n", event->value("type", "").c_str(),
                    event->value("id", "").c_str(), (unsigned long long)begin, (unsigned long long)ns());
        return true;
    } catch (const std::exception &e) {
        std::cerr << "Preparing Goo window: " << e.what() << '\n';
        return false;
    }
}
extern "C" bool goo_surface_take(Window *w, const Surface *s, Command *cmd) {
    return w->live && w->live->take(*s, *cmd);
}
extern "C" void goo_surface_finish(Window *w, bool ok) {
    w->live->finish(ok);
}
extern "C" void goo_window_close(Window *w) {
    delete w;
}
extern "C" Uint32 goo_window_wake(Window *w) {
    return w->gallery ? w->gallery->models.wake : w->workspace->http.wake;
}
extern "C" const goo_scene::MeshView *goo_window_mesh(Window *w, const char *id) {
    if (w->gallery && w->gallery->mounted && w->gallery->meta.at("page") == w->gallery->meshPage)
        for (const auto &node : w->gallery->nodes)
            if (node.item.id == id && node.item.value == w->gallery->meshKey)
                return w->gallery->mounted->draw(node.item.w, node.item.h);
    return nullptr;
}

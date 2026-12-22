#pragma once
#include "../../goo/host/bundle.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include "typography.hpp"

// Native device ABI v1. Enki owns the closure. Event replies are borrowed
// until the next call, so project only what the stage sends on this event.
struct FoilStage {
    using Json = goo_plan::Json;
    using Clock = std::chrono::steady_clock;
    Json manifest, state, providers, plates = Json::array();
    Plan vm;
    std::unique_ptr<Typography> typography;
    int width = 1, height = 1;
    Clock::time_point start;

    bool uses(const char *address) const {
        if (providers.is_null()) return false;
        for (const auto &binding : providers.at("bindings"))
            if (binding.at("selected") == address) return true;
        return false;
    }

    void open(const char *dir, const std::string &inventory = "", size_t maxLines=48) {
        std::ifstream file(std::filesystem::path(dir) / "site.pin.json");
        goo_plan::require(file.good(), "Missing site.pin.json");
        FoilStage stage;
        stage.vm.reset(goo_create());
        if (!stage.vm) throw std::bad_alloc();
        goo_plan::open_bundle(stage.vm.get(), Json::parse(file));
        stage.start = Clock::now();
        stage.manifest = stage.call("manifest", 0, 0, "", "00000000|||0|0", 1, 1, 1);
        goo_plan::require(stage.manifest.at("engine") == 1, "Unsupported Foil stage version");
        std::string available = inventory;
        if (stage.manifest.contains("fontSet")) {
            stage.typography = std::make_unique<Typography>(dir, stage.manifest.at("fontSet"),maxLines);
            if (!available.empty()) available += '|';
            available += Typography::address;
        }
        if (stage.manifest.value("provision", false)) {
            stage.providers = stage.call("providers", 0, 0, available, "00000000|||0|0", 1, 1, 1);
            if (!stage.providers.at("ready").get<bool>())
                throw std::runtime_error("Missing required providers: " + stage.providers.at("missing").dump());
        }
        *this = std::move(stage);
    }

    const Typography::Layout& shape(const Json& spec) const {
        goo_plan::require(typography != nullptr, "Missing typography provider");
        return typography->shape(spec);
    }

    // Goo already has typed fields. Borrow the text on cache hits.
    const Typography::Layout& shape(const std::string& text,const std::string& face,int px,int width) const {
        goo_plan::require(typography != nullptr, "Missing typography provider");
        return typography->shape(text,face,px,width);
    }

    bool send(std::string op, int x = 0, int y = 0, std::string key = "",
              std::string attrs = "00000000|mouse|mouse|0|0") {
        using goo_plan::require;
        bool resize = op == "resize" || op == "init";
        require(vm && (resize || !state.is_null()), "Resize the stage before input");
        int w = resize ? std::max(1, x) : width, h = resize ? std::max(1, y) : height;
        if (resize) {
            op = state.is_null() ? "init" : "resize";
            x = y = 0;
        }
        if (op == "key" || op == "keyup") {
            auto keys = manifest.find(op == "key" ? "keyDown" : "keyUp");
            if (keys != manifest.end() && std::find(keys->begin(), keys->end(), key) == keys->end())
                return false;
        }
        auto time = std::chrono::ceil<std::chrono::milliseconds>(Clock::now() - start).count();
        Json layout;
        if (resize && !manifest.value("inlinePlates", false)) {
            layout = call("layout", x, y, key, attrs, w, h, time);
            require(layout.is_array() && std::all_of(layout.begin(), layout.end(),
                    [](const Json &group) { return group.is_array(); }), "Invalid stage layout");
        }
        Json next = call(op, x, y, key, attrs, w, h, time);
        // A continuation may replace part of the reply. Publish only the final
        // result, keeping the previous token and plates intact on failure.
        for (unsigned i=0; next.contains("shape") && !next.at("shape").is_null(); ++i) {
            require(typography != nullptr, "Missing typography provider");
            require(i<8, "Too many shape requests");
            const auto &token = next.at("token").get_ref<const std::string&>();
            auto gaps = typography->measure(next.at("shape"));
            auto reply = call("shaped", x, y, gaps, attrs, w, h, time, &token);
            next.erase("shape");
            next.update(reply);
        }
        require(next.at("token").is_string(), "Missing Foil session token");
        for (auto field : {"items", "controls"})
            require(!next.contains(field) || next[field].is_array(), "Invalid stage projection");
        bool dirty = resize || next.contains("items") || next.contains("plates") || next.contains("runs") ||
                     state.value("still", Json()) != next.value("still", Json());
        if (auto updates = next.find("plates"); updates != next.end()) {
            require(updates->is_object(), "Invalid plate update");
            // Validate the entire patch before replacing any retained plate.
            std::vector<unsigned> indices;
            for (const auto &[id, items] : updates->items()) {
                unsigned index=0;
                auto end = id.data() + id.size();
                auto [ptr, ec] = std::from_chars(id.data(), end, index);
                require(ec == std::errc{} && ptr == end && (id.size() == 1 || id[0] != '0') &&
                        index < 65536 && items.is_array(), "Invalid plate");
                indices.push_back(index);
            }
            auto &dest = layout.is_null() ? plates : layout;
            auto index = indices.begin();
            for (auto &items : *updates) dest[*index++] = std::move(items);
            next.erase(updates);
        }
        // Absent geometry is retained, but transient device effects never are.
        for (auto field : {"items", "controls", "runs"})
            if (!next.contains(field))
                next[field] = state.contains(field) ? std::move(state[field]) : Json::array();
        if (!layout.is_null()) plates = std::move(layout);
        state = std::move(next);
        width = w;
        height = h;
        return dirty;
    }

private:
    Json call(const std::string &op, int x, int y, const std::string &key,
              const std::string &attrs, int w, int h, int64_t now, const std::string *token=nullptr) const {
        using std::to_string;
        std::string fields[] = {token ? *token : state.is_null() ? "" : state.at("token").get<std::string>(), op,
                                to_string(std::max(0, x)), to_string(std::max(0, y)), key,
                                to_string(std::max<int64_t>(1, now)), to_string(w), to_string(h), attrs};
        const char *args[9];
        for (unsigned i = 0; i < 9; ++i) {
            goo_plan::require(fields[i].find('\0') == std::string::npos, "NUL in stage argument");
            args[i] = fields[i].c_str();
        }
        Value result = goo_call(vm.get(), 9, args);
        if (!result) throw std::runtime_error(goo_error(vm.get()));
        return goo_plan::project(result);
    }
};

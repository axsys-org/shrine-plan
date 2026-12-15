#pragma once
#include "profile.hpp"
#include <SDL3/SDL.h>
#include <curl/curl.h>
#include <uuid/uuid.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

namespace goo_plan {
inline string new_id() {
    uuid_t id;
    char text[37];
    uuid_generate_random(id);
    uuid_unparse_lower(id, text);
    return text;
}
inline Json inspect(PinSession *vm, const Json &args) {
    auto path = args.empty() ? Json::array() : args.at(0);
    require(path.is_array() && path.size() <= 256, "Invalid pin path");
    std::vector<uint32_t> indices;
    for (auto &n : path)
        indices.push_back(integer(n));
    unsigned start = args.size() < 2 ? 0 : integer(args.at(1));
    require(!goo_inspect(vm, indices.size(), indices.data(), start), "Unknown pin");
    auto *out = goo_output(vm);
    uint32_t info[3];
    memcpy(info, out + 32, sizeof(info));
    Json parts = Json::array();
    for (size_t i = 44; i < goo_output_size(vm); i += 32)
        parts.push_back(hex(out + i, 32));
    const char *names[] = {"atom", "law", "application"};
    return {{"hash", hex(out, 32)}, {"count", info[0]}, {"kind", names[info[1]]},
            {"arity", info[2]},     {"parts", parts},   {"start", start}};
}

// A live window is a capability, not a listener. Only the optional pairing
// thread touches HTTP. All inspection and dispatch stay on the SDL thread.
struct Peer {
    PinSession *vm;
    const Profile *profile;
    string session = new_id(), origin, key, entry, pin, buffer;
    Uint32 wake;
    std::mutex mutex;
    std::condition_variable cv;
    Json packet, result;
    std::atomic<bool> stop = false;
    std::thread thread;
    Peer(PinSession *vm, const string &url, string entry, string pin, Uint32 wake, const Profile *profile)
        : vm(vm), profile(profile), entry(entry), pin(pin), wake(wake) {
        string prefix = "http://127.0.0.1:";
        auto end = url.find("/#live=");
        require(url.starts_with(prefix) && end != string::npos && end > prefix.size(),
                "Expected private live preview URL");
        auto port = url.substr(prefix.size(), end - prefix.size());
        origin = url.substr(0, end);
        key = url.substr(end + 7);
        require(port.size() <= 5 && port.find_first_not_of("0123456789") == string::npos && std::stoi(port) <= 65535 &&
                    key.size() == 64 && key.find_first_not_of("0123456789abcdef") == string::npos,
                "Invalid live capability");
        thread = std::thread([this] {
            if (!post(true, {{"entry", this->entry}, {"pin", this->pin}, {"profiling", this->profile != nullptr}}) && !stop)
                std::cerr << "Live preview disconnected. The window remains local.\n";
        });
    }
    ~Peer() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        cv.notify_all();
        thread.join();
    }
    static int interrupted(void *p, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
        return static_cast<Peer *>(p)->stop ? 1 : 0;
    }
    static size_t receive(char *data, size_t n, size_t length, void *p) {
        Peer &live = *static_cast<Peer *>(p);
        try {
            live.buffer.append(data, n * length);
            if (live.buffer.size() > 2 * 1024 * 1024) return 0;
            size_t end;
            while ((end = live.buffer.find('\n')) != string::npos) {
                string line = live.buffer.substr(0, end);
                live.buffer.erase(0, end + 1);
                if (line.empty()) {
                    std::cerr << "Paired " << live.entry << " with Eden\n";
                    continue;
                }
                std::unique_lock lock(live.mutex);
                live.packet = Json::parse(line);
                live.result = nullptr;
                SDL_Event event{};
                event.type = live.wake;
                if (!SDL_PushEvent(&event)) return 0;
                live.cv.wait(lock, [&] { return live.stop || !live.result.is_null(); });
                if (live.stop) return 0;
                Json response = {{"id", live.packet.at("id")}, {"result", std::move(live.result)}};
                live.packet = nullptr;
                lock.unlock();
                live.post(false, std::move(response));
            }
            return n * length;
        } catch (...) {
            return 0;
        }
    }
    bool post(bool registration, Json data) {
        data["session"] = session;
        string url = origin + (registration ? "/_live/register" : "/_live/reply"), body = data.dump();
        CURL *c = curl_easy_init();
        if (!c) return false;
        curl_slist *headers = curl_slist_append(nullptr, "Content-Type: application/json");
        headers = curl_slist_append(headers, ("Origin: " + origin).c_str());
        headers = curl_slist_append(headers, ("Authorization: Bearer " + key).c_str());
        curl_easy_setopt(c, CURLOPT_URL, url.c_str());
        curl_easy_setopt(c, CURLOPT_PROXY, "");
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 2000L);
        curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, registration ? 0L : 5000L);
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, interrupted);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, this);
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
        if (registration) {
            curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
            curl_easy_setopt(c, CURLOPT_WRITEDATA, this);
        }
        bool ok = curl_easy_perform(c) == CURLE_OK;
        curl_easy_cleanup(c);
        curl_slist_free_all(headers);
        return ok;
    }
    template<class Handler> bool take(Handler answer) {
        std::lock_guard lock(mutex);
        if (packet.is_null() || !result.is_null()) return false;
        try {
            auto &request = packet.at("request"), &args = request.at("args");
            require(args.is_array(), "Invalid arguments");
            const auto now = std::chrono::system_clock::now().time_since_epoch();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now).count() >= packet.at("expires").get<int64_t>())
                result = {{"status", 504}};
            else if (request.at("method") == "inspectPin")
                result = inspect(vm, args);
            else if (request.at("method") == "profile")
                result = Profile::read(profile, args);
            else
                result = answer(request, args);
        } catch (const std::exception &e) {
            result = {{"status", 400}};
        }
        if (result.is_null()) return true;
        cv.notify_one();
        return false;
    }
    void finish(bool ok) {
        std::lock_guard lock(mutex);
        result = {{"status", ok ? 200 : 500}, {"ok", ok}};
        cv.notify_one();
    }
};
} // namespace goo_plan

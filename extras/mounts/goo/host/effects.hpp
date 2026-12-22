// Keep user-mediated file access outside the pin. Capture the token that
// requested export. A cancelled or failed export leaves the target intact.
struct Export {
    string name, binding, token;
    unsigned chunks;
};
void save_file(std::stop_token stop, PinSession *gallery, Export file) try {
    if (stop.stop_requested()) return;
    string name = fs::path(file.name).filename();
    string arg = "--filename=" + name;
    const char *args[] = {"zenity", "--file-selection", "--save", "--confirm-overwrite", arg.c_str(), nullptr};
    Process picker(SDL_CreateProcess(args, true));
    require(bool(picker), SDL_GetError());
    int status = 1;
    while (!SDL_WaitProcess(picker.get(), false, &status)) {
        if (stop.stop_requested()) return;
        SDL_Delay(16);
    }
    size_t length = 0;
    char *path = (char *)SDL_ReadProcess(picker.get(), &length, &status);
    string dest = path ? string(path, length) : "";
    SDL_free(path);
    if (status || dest.empty()) return;
    if (dest.back() == '\n') dest.pop_back();
    // Resolve the captured model once, after the user accepts the destination.
    Plan vm{goo_create()};
    require(vm && goo_document(vm.get(), gallery, file.token.c_str(), file.binding.c_str()), "Cannot open export");
    string temp = dest + ".goobase-XXXXXX";
    int fd = mkstemp(temp.data());
    if (fd < 0) throw std::runtime_error("Cannot create export file");
    try {
        for (unsigned k = 0; k < file.chunks; k++) {
            if (stop.stop_requested()) throw std::runtime_error("Export cancelled");
            Value chunk;
            require(goo_chunk(vm.get(), k, &chunk), "Cannot read export");
            auto data = text(chunk);
            for (size_t at = 0; at < data.size();) {
                auto n = write(fd, data.data() + at, data.size() - at);
                if (n < 0 && errno == EINTR) continue;
                require(n > 0, "Cannot write export");
                at += n;
            }
        }
        int result = close(fd);
        fd = -1;
        require(!stop.stop_requested() && !result && !rename(temp.c_str(), dest.c_str()), "Cannot finish export");
    } catch (...) {
        if (fd >= 0) close(fd);
        unlink(temp.c_str());
        throw;
    }
} catch (const std::exception &e) {
    if (!stop.stop_requested()) SDL_Log("Export failed: %s", e.what());
}
void effects(NativeFoot &files, Export &save, const Json &event, const Json &out, const string &token) {
    if (out.contains("consoleMessage")) std::cout << str(out.at("consoleMessage")) << std::endl;
    if (event.at("type") != "activate") return;
    if (out.contains("desktopNotification")) {
        auto &n = out.at("desktopNotification");
        const char *args[] = {"/usr/bin/notify-send",     "--app-name=Goobase",      "--",
                              str(n.at("title")).c_str(), str(n.at("body")).c_str(), nullptr};
        if (auto proc = SDL_CreateProcess(args, false)) SDL_DestroyProcess(proc);
    }
    if (out.contains("saveFile")) {
        if (files.busy()) return SDL_Log("Export busy");
        const auto &file = out.at("saveFile");
        save = {str(file.at("name")), str(file.at("binding")), token, integer(file.at("chunks"))};
        if (!files.signal()) {
            save = {};
            SDL_Log("Export unavailable");
        }
    }
}

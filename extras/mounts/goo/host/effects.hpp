// Keep user-mediated file access outside the pin. Capture the token that
// requested export. A cancelled or failed export leaves the target intact.
void save_file(PinSession *vm, const Json &file, const string &token) {
    string name = fs::path(str(file.at("name"))).filename();
    string arg = "--filename=" + name;
    const char *args[] = {"zenity", "--file-selection", "--save", "--confirm-overwrite", arg.c_str(), nullptr};
    auto picker = SDL_CreateProcess(args, true);
    if (!picker) return;
    int status = 1;
    size_t length = 0;
    char *path = (char *)SDL_ReadProcess(picker, &length, &status);
    SDL_DestroyProcess(picker);
    string dest = path ? string(path, length) : "";
    SDL_free(path);
    if (status || dest.empty()) return;
    if (dest.back() == '\n') dest.pop_back();
    string temp = dest + ".goobase-XXXXXX";
    int fd = mkstemp(temp.data());
    if (fd < 0) throw std::runtime_error("Cannot create export file");
    try {
        auto count = integer(file.at("chunks"));
        for (unsigned k = 0; k < count; k++) {
            auto part = project(stage(vm, token, "project", "file-chunk", str(file.at("binding")), std::to_string(k), "1"));
            auto &data = str(part.at("fileText"));
            for (size_t at = 0; at < data.size();) {
                auto n = write(fd, data.data() + at, data.size() - at);
                if (n < 0 && errno == EINTR) continue;
                require(n > 0, "Cannot write export");
                at += n;
            }
        }
        int result = close(fd);
        fd = -1;
        require(!result && !rename(temp.c_str(), dest.c_str()), "Cannot finish export");
    } catch (...) {
        if (fd >= 0) close(fd);
        unlink(temp.c_str());
        throw;
    }
}
void effects(PinSession *vm, const Json &event, const Json &out, const string &token) {
    if (out.contains("consoleMessage")) std::cout << str(out.at("consoleMessage")) << std::endl;
    if (event.at("type") != "activate") return;
    if (out.contains("desktopNotification")) {
        auto &n = out.at("desktopNotification");
        const char *args[] = {"/usr/bin/notify-send",     "--app-name=Goobase",      "--",
                              str(n.at("title")).c_str(), str(n.at("body")).c_str(), nullptr};
        if (auto proc = SDL_CreateProcess(args, false)) SDL_DestroyProcess(proc);
    }
    if (out.contains("saveFile")) try {
            save_file(vm, out.at("saveFile"), token);
        } catch (const std::exception &e) {
            std::cerr << "Export failed: " << e.what() << '\n';
        }
}

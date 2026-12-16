// Development-only consumer of goo_shader/publish. Keep the compiler warm,
// but give each publication a fresh module table so no old source survives.
#include "shader_compiler.hpp"
#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>
#include <thread>

using namespace shader_compiler;
using Clock = std::chrono::steady_clock;

static double ms(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

static bool publish(ComPtr<slang::IGlobalSession>* globals, const Request& request) {
    // Slang allows parallel compilation with distinct global sessions.
    Variant variants[2];
    bool success[2];
    auto start = Clock::now();
    auto build = [&](int i) { success[i] = variants[i].compile(globals[i], request, i != 0); };
    std::jthread buffer(build, 1);
    build(0);
    buffer.join();
    for (int i = 0; i < 2; ++i) {
        if (success[i]) continue;
        variants[i].diagnostics();
        return false;
    }
    const double elapsed = ms(start);
    start = Clock::now();
    for (const Variant& variant : variants) if (!validate(variant)) return false;
    fprintf(stderr, "Slang %.1f ms, validation %.1f ms.\n", elapsed, ms(start));
    FILE* file = fopen("paints.tmp", "wb");
    if (!file) return false;
    bool ok = write_package(file, variants);
    if (fclose(file) || !ok || rename("paints.tmp", "paints.frag")) return false;
    return true;
}

int main(int argc, char** argv) {
    if (argc != 4) return 1;
    const char* paths[] = {"-I", argv[1], "-I", argv[2], "-I", argv[3]};
    ComPtr<slang::IGlobalSession> globals[2];
    for (auto& global : globals)
        if (SLANG_FAILED(slang::createGlobalSession(global.writeRef()))) return 1;
    std::string line, source;
    bool writing = false;
    while (std::getline(std::cin, line)) {
        if (line == "GOO-PAINT-BEGIN") {
            source.clear();
            writing = true;
        } else if (writing && line == "GOO-PAINT-END") {
            writing = false;
            fprintf(stderr, "Compiling paint…\n");
            if (!publish(globals, {"paints.slang", source.c_str(), "fragmentMain", SLANG_STAGE_FRAGMENT, 6, paths}))
                fprintf(stderr, "Compilation failed. The previous paint is still active.\n");
        } else if (writing) {
            source += line;
            source += '\n';
        } else {
            fprintf(stderr, "%s\n", line.c_str());
        }
    }
}

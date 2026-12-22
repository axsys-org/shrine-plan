#pragma once
#include "petafab/live.h"

namespace scene {
using petafab::LiveShader;
inline void attach(LiveShader& shader, Device* device, GooRuntime* app, const char* package,
                   Format format=Format::undefined, LiveShader* reader=nullptr) {
    check(shader.open("./liblive_shader.so",device,app,package,format,nullptr,reader),
          "missing live shader binding (build with GOO_EDEN=1)");
}
}

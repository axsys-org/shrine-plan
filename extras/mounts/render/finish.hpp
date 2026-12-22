#pragma once
#include "reload.hpp"

inline void open_finish(LiveShader& shader,Service& service,Renderer& target,Format format) {
    attach(shader,target.device,service.app.get(),"surface.vertex",format);
}

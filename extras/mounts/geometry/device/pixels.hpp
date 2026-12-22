#pragma once
#include "camera.hpp"

static std::vector<byte> pixels(Program& gpu,Target& target,const char* path) {
    auto image=gpu.read(target.surface,uint64(target.side)*target.side*4);
    std::ofstream out(path,std::ios::binary);
    out<<"P6\n"<<target.side<<" "<<target.side<<"\n255\n";
    unsigned lit=0;
    for (size_t i=0;i<image.size();i+=4) {
        out.write(reinterpret_cast<const char*>(image.data()+i),3);
        lit+=image[i]||image[i+1]||image[i+2];
    }
    check(out && lit>0,"empty render");
    return image;
}

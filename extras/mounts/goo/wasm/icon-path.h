// display-plan.h contains only curves lowered from validated geometry pins.
// Index zero denotes an ordinary paint item. Coordinates are y-up.
namespace goo_outlines {
constexpr unsigned count=sizeof(paths)/sizeof(*paths);
static inline float2 point(unsigned value) {
    return {float(value%32768)/8192.f-1.f,float(value/32768)/8192.f-1.f};
}
static inline bool load(unsigned index,CurvePath& path) {
    if(!index || index>count) return false;
    const unsigned* words=paths[index-1];
    while(*words) {
        unsigned edges=*words++;
        float2 pen=point(*words++);
        for(unsigned i=0;i<edges;++i) {
            const float2 control=point(*words++),end=point(*words++);
            if(!path.add(pen,control,end)) return false;
            pen=end;
        }
    }
    return path.count!=0;
}
}

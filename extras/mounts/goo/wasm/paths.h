// Same outline decomposition and band order as native. A band uses an
// offset in a uint4 texture instead of a GPU virtual address.
using uint32 = unsigned;
using uint64 = unsigned long long;
using float2 = float __attribute__((ext_vector_type(2)));
using float4 = float __attribute__((ext_vector_type(4)));
struct PathCurve { float2 a,b,c; };
#include "outline.h"

static constexpr unsigned pathBands=8;
struct PathStore {
    static constexpr unsigned capacity=1024;
    std::vector<float4> data;
    bool append(const CurvePath& path,float4 bounds,unsigned& first,bool geometry=false) {
        // Reserve 128 outlines and 16K band curves for non-font geometry.
        const unsigned limit=1024*512-(geometry?0:128*2*pathBands+16384*2);
        first=data.size();
        data.resize(first+2*pathBands);
        for(unsigned axis=0;axis<2;++axis) {
            const unsigned cross=1-axis;
            const float low=bounds[cross],step=(bounds[cross+2]-low)/pathBands;
            for(unsigned i=0;i<pathBands;++i) {
                unsigned order[CurvePath::limit];
                const unsigned n=band_order(path,axis,low+step*i-1.f/1024.f,low+step*(i+1)+1.f/1024.f,order);
                if(data.size()+2*n>limit) {data.resize(first);return false;}
                data[first+axis*pathBands+i]={float(data.size()),float(n),0,0};
                for(unsigned j=0;j<n;++j) {
                    const PathCurve& p=path.curves[order[j]];
                    data.push_back(float4{p.a.x,p.a.y,p.b.x,p.b.y});
                    data.push_back(float4{p.c.x,p.c.y,0,0});
                }
            }
        }
        return true;
    }
};
#include "font_outline.h"
static PathStore store;
static FontPaths outlines;
float* paths() { return reinterpret_cast<float*>(store.data.data()); }
int pathCount() { return store.data.size(); }

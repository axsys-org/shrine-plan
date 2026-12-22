// The same Foil importer and weld pass serve both the standalone viewer and the gallery.
#include "model.hpp"

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    Plan vm{goo_create()};
    std::vector<float4> points, normals;
    std::vector<uint32> triangles;
    if (!vm || !model::unpack(model::send(vm.get(),0,0,0,argv[1]),points,triangles,normals)) {
        fprintf(stderr,"Could not prepare binary STL %s\n",argv[1]);
        return 1;
    }
    FILE* out = fopen(argv[2],"wb");
    if (!out) return 1;
    const uint32 header[] = {0x314d4650, uint32(points.size()), uint32(triangles.size())};
    const bool ok = fwrite(header,sizeof(header),1,out)==1 &&
        fwrite(points.data(),sizeof(float4),points.size(),out)==points.size() &&
        fwrite(normals.data(),sizeof(float4),normals.size(),out)==normals.size() &&
        fwrite(triangles.data(),sizeof(uint32),triangles.size(),out)==triangles.size();
    if (fclose(out) || !ok) return 1;
    printf("%zu vertices, %zu triangles\n",points.size(),triangles.size()/3);
}

// Keep the atlas shader's local pixel coordinates for glyphs and materials.
// The last two words of the browser viewport block are reserved by the atlas.
#define vertexMain atlasVertex
#include "atlas.slang"
#undef vertexMain

[shader("vertex")]
#ifdef PETAFAB_WEBGL
Vertex vertexMain(AtlasInstance v) {
    Vertex o = atlasVertex(v);
#else
Vertex vertexMain(uint vertex : SV_VertexID, uint id : SV_InstanceID) {
    Vertex o = atlasVertex(vertex, id);
#endif
    o.position.y = 1.0 - (o.pixel.y + root.reserved.y) * root.to_clip.y;
    return o;
}

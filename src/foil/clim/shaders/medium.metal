#include <metal_stdlib>
using namespace metal;
#include "hb_gpu_vertex.msl.inc"
#include "hb_gpu_fragment.msl.inc"
// All colors and output use premultiplied linear RGBA.
struct Item {
  float4 affine0, affine1;
  float4 bounds, color;
  uint location, mode, width, height;
};
struct Clip { float4 inverse0, inverse1, bounds; };
struct Root {
  const device uchar* base;
  uint atlas_offset, clip_count;
  uint4 reserved;
  float2 viewport, pad;
};
struct Scope { float4 affine0, affine1; uint clip_count; uint shift_offset, fixed_clip_count, pad2; };
struct Varyings {
  float4 position [[position]];
  float2 uv;
  uint primitive_offset [[flat]];
  uint scope_offset [[flat]];
};
vertex Varyings medium_vertex(uint vid [[vertex_id]], uint instance [[instance_id]],
                              constant Root& root [[buffer(0)]]) {
  const bool scoped = root.reserved.y != 0;
  const uint2 entry = scoped
      ? reinterpret_cast<const device uint2*>(root.base + 48)[instance] : uint2(0);
  const uint offset = scoped ? entry.x : (root.reserved.x
      ? reinterpret_cast<const device uint*>(root.base + 48)[instance] : 0);
  const device uchar* base = root.base + offset;
  Item item = *reinterpret_cast<const device Item*>(base + 48);
  if (scoped) {
    const Scope scope = *reinterpret_cast<const device Scope*>(root.base + entry.y);
    float3 x = item.affine0.xyz, y = item.affine1.xyz;
    item.affine0.xyz = scope.affine0.x * x + scope.affine0.y * y
                      + float3(0, 0, scope.affine0.z);
    item.affine1.xyz = scope.affine1.x * x + scope.affine1.y * y
                      + float3(0, 0, scope.affine1.z);
    if (scope.shift_offset) {
      float4 xform = *reinterpret_cast<const device float4*>(root.base + scope.shift_offset);
      item.affine0.xyz = item.affine0.xyz * xform.x + float3(0, 0, xform.z);
      item.affine1.xyz = item.affine1.xyz * xform.y + float3(0, 0, xform.w);
    }
  }
  const uint corners[6] = {0, 1, 2, 2, 1, 3};
  uint corner = corners[vid % 6];
  float2 uv = mix(item.bounds.xy, item.bounds.zw,
                 float2(float(corner & 1), float(corner >> 1)));
  float2 local = (item.mode == 0 || item.mode == 6) ? float2(uv.x, -uv.y) : uv;
  float2 pos = float2(dot(item.affine0.xyz, float3(local, 1)),
                      dot(item.affine1.xyz, float3(local, 1)));
  if (item.mode == 0 || item.mode == 6) {
    float a = item.affine0.x, c = -item.affine0.y;
    float b = item.affine1.x, d = -item.affine1.y;
    float det = a*d-b*c;
    float4 inverse = float4(d, -c, -b, a) / det;
    // Grow in device coordinates and map the same displacement into the
    // coverage coordinates. This also works for reflection and shear.
    float2 center = float2(dot(item.affine0.xyz, float3((item.bounds.x+item.bounds.z)*.5,
                                                       -(item.bounds.y+item.bounds.w)*.5,1)),
                           dot(item.affine1.xyz, float3((item.bounds.x+item.bounds.z)*.5,
                                                       -(item.bounds.y+item.bounds.w)*.5,1)));
    float2 delta = sign(pos-center);
    pos += delta;
    uv += float2(dot(inverse.xy,delta),dot(inverse.zw,delta));
  }
  Varyings out;
  out.position = float4(pos * 2 / root.viewport - 1, 0, 1);
  out.uv = uv;
  out.primitive_offset = offset;
  out.scope_offset = scoped ? entry.y : 0;
  return out;
}
float4 image_pixel(const device short4* atlas, int2 p, uint width, uint height) {
  p = clamp(p,int2(0),int2(width-1,height-1));
  uint rgba = reinterpret_cast<const device uint*>(atlas)[p.y*width+p.x];
  return float4(rgba&255,(rgba>>8)&255,(rgba>>16)&255,(rgba>>24)&255)/255.0;
}
// UI material ABI v1. Geometry and clipping remain authoritative on the CPU.
// Linear straight input colors; return straight RGB, caller applies alpha.
struct UiMaterial {
  float2 uv, local, size;
  float4 base;
  float scale, theme, flags, edge, grain, time, age, seed, custom;
};
// __MATERIAL_BEGIN__
float3 ui_material(UiMaterial p) {
  uint state = uint(p.flags);
  float3 color = p.base.rgb;
  bool pressed = (state & 2u) != 0;
  float band = min(min(p.local.x, p.local.y), min(p.size.x-p.local.x,p.size.y-p.local.y));
  if (p.theme >= 1.0f) {
    float edge = band < 2.0f / max(p.scale, 1.0f) ? 1.0f : 0.0f;
    float light = (p.local.x < 2.0f || p.local.y < 2.0f) ? 1.0f : -1.0f;
    color += edge * light * (pressed ? -.17f : .17f) * p.edge;
  }
  if (p.theme >= 2.0f) {
    float noise = fract(sin(dot(floor(p.local * p.grain), float2(12.9898,78.233)) + p.seed) * 43758.5453);
    color += (noise - .5f) * .045f;
    color *= .97f + .03f * cos(p.uv.y * 3.14159f);
    if ((state & 1024u) != 0) color += .045f * sin(p.local.x * .05f - p.time * 2.0f);
  }
  float transition = p.theme < 1.0f ? 1.0f : smoothstep(0.0f, .12f, p.age);
  if (pressed) color *= 1.0f - .12f * transition;
  else if ((state & 8u) != 0) color += .035f * transition;
  if ((state & 1u) != 0) color = mix(color, float3(.58f), .25f);
  return clamp(color, 0.0f, 1.0f);
}
// __MATERIAL_END__
fragment float4 medium_fragment(Varyings in [[stage_in]], constant Root& root [[buffer(0)]]) {
  const device uchar* base = root.base + in.primitive_offset;
  uint2 info = *reinterpret_cast<const device uint2*>(base + 8);
  const uint atlas_offset = info.x, clip_count = info.y;
  float2 item_pos = in.position.xy;
  if (in.scope_offset) {
    const device uchar* scope_base = root.base + in.scope_offset;
    const Scope scope = *reinterpret_cast<const device Scope*>(scope_base);
    const uint fixed_clips = scope.fixed_clip_count;
    for (uint i = 0; i < fixed_clips; ++i) {
      Clip clip = reinterpret_cast<const device Clip*>(scope_base + 48)[i];
      float2 p = float2(dot(clip.inverse0.xyz, float3(in.position.xy, 1)),
                        dot(clip.inverse1.xyz, float3(in.position.xy, 1)));
      if (any(p < clip.bounds.xy) || any(p >= clip.bounds.zw)) discard_fragment();
    }
    if (scope.shift_offset) {
      float4 xform = *reinterpret_cast<const device float4*>(root.base + scope.shift_offset);
      item_pos = (in.position.xy - xform.zw) / xform.xy;
    }
    float2 sp = item_pos - float2(scope.affine0.z, scope.affine1.z);
    float sa = scope.affine0.x, sb = scope.affine0.y, sc = scope.affine1.x, sd = scope.affine1.y;
    float sdet = sa * sd - sb * sc;
    if (abs(sdet) > 1e-6f) item_pos = float2(sd * sp.x - sb * sp.y, -sc * sp.x + sa * sp.y) / sdet;
    for (uint i = fixed_clips; i < scope.clip_count; ++i) {
      Clip clip = reinterpret_cast<const device Clip*>(scope_base + 48)[i];
      float2 p = float2(dot(clip.inverse0.xyz, float3(item_pos, 1)),
                        dot(clip.inverse1.xyz, float3(item_pos, 1)));
      if (any(p < clip.bounds.xy) || any(p >= clip.bounds.zw)) discard_fragment();
    }
  }
  for (uint i=0; i<clip_count; ++i) {
    Clip clip = reinterpret_cast<const device Clip*>(base + 128)[i];
    float2 p = float2(dot(clip.inverse0.xyz,float3(item_pos,1)),
                      dot(clip.inverse1.xyz,float3(item_pos,1)));
    if (any(p < clip.bounds.xy) || any(p >= clip.bounds.zw)) discard_fragment();
  }
  Item item = *reinterpret_cast<const device Item*>(base + 48);
  // Mode 3 is an isolated layer copied into GPU-only storage. Its pointer is
  // relocated with the frame arena; it never travels through PLAN/CPU pixels.
  const device short4* atlas = item.mode == 3
      ? *reinterpret_cast<const device short4* const device*>(base + 16)
      : reinterpret_cast<const device short4*>(base + atlas_offset);
  if (item.mode == 5) {
    float2 px = max(fwidth(in.uv), float2(.00001f));
    float2 distance = min(in.uv-item.bounds.xy,item.bounds.zw-in.uv) / px;
    float coverage = 1.0f - smoothstep(.65f, 1.15f, min(distance.x,distance.y));
    return float4(item.color.rgb * item.color.a * coverage, item.color.a * coverage);
  }
  if (item.mode == 4) {
    const device float4* params = reinterpret_cast<const device float4*>(base + atlas_offset);
    float2 size = max(item.bounds.zw - item.bounds.xy, float2(.0001f));
    float theme = params[0].x;
    if (theme >= 9.5f && theme < 10.5f) {
      // Theme 10: Architectural dot-grid canvas
      float2 local = in.uv - item.bounds.xy;
      float spacing = max(params[0].z, 4.0f);
      float rad = max(params[0].w, 0.4f);
      float strength = clamp(params[2].x, 0.0f, 1.0f);
      float2 cell = fract(local / spacing) - 0.5f;
      float dist = length(cell * spacing);
      float aa = max(length(fwidth(local)) * 0.5f, 0.35f);
      float dot_cov = 1.0f - smoothstep(rad - aa, rad + aa, dist);
      float3 dot_col = item.color.rgb * (1.0f - strength);
      float3 rgb = mix(item.color.rgb, dot_col, dot_cov);
      return float4(rgb * item.color.a, item.color.a);
    }
    if (theme >= 10.5f && theme < 11.5f) {
      // Theme 11: Analytical SDF rounded card / pill / window with soft shadow & 1px border
      float2 local = in.uv - item.bounds.xy;
      float rad = max(params[0].z, 0.0f);
      float bw = max(params[0].w, 0.0f);
      float pad = max(params[1].w, 0.0f);
      float sh_blur = max(params[2].x, 0.0f);
      float sh_op = clamp(params[2].y, 0.0f, 1.0f);
      float bd_gray = clamp(params[2].z, 0.0f, 1.0f);
      float bd_alpha = clamp(params[2].w, 0.0f, 1.0f);
      float sh_y = params[3].x;
      float2 inner = max(size - float2(pad * 2.0f), float2(1.0f));
      float2 half_sz = inner * 0.5f;
      float r = min(rad, min(half_sz.x, half_sz.y));
      float2 p_rel = local - size * 0.5f;
      float2 q = abs(p_rel) - half_sz + r;
      float d = length(max(q, 0.0f)) + min(max(q.x, q.y), 0.0f) - r;
      float aa = max(length(fwidth(local)) * 0.55f, 0.5f);
      float fill_cov = 1.0f - smoothstep(-aa, aa, d);
      float inner_cov = bw > 0.0f ? (1.0f - smoothstep(-bw - aa, -bw + aa, d)) : fill_cov;
      float bd_cov = clamp(fill_cov - inner_cov, 0.0f, 1.0f) * bd_alpha;
      float fill_a = item.color.a * fill_cov;
      float3 fill_rgb = mix(item.color.rgb, float3(bd_gray), bd_cov);
      float sh_a = 0.0f;
      if (sh_blur > 0.01f && sh_op > 0.001f) {
        float2 ps = p_rel - float2(0.0f, sh_y);
        float2 qs = abs(ps) - half_sz + r;
        float ds = length(max(qs, 0.0f)) + min(max(qs.x, qs.y), 0.0f) - r;
        float dist_out = max(ds, 0.0f);
        float sigma = max(sh_blur * 0.55f, 1.0f);
        sh_a = sh_op * exp(-(dist_out * dist_out) / (2.0f * sigma * sigma));
      }
      // Composite fill (over) dark shadow (premultiplied linear RGBA)
      float out_a = fill_a + sh_a * (1.0f - fill_a);
      float3 out_premul = fill_rgb * fill_a;
      if (out_a <= 0.0005f) discard_fragment();
      return float4(out_premul, out_a);
    }
    if (theme >= 11.5f && theme < 12.5f) {
      // Theme 12: Frosted light modal veil with gentle vignette
      float2 uv = (in.uv - item.bounds.xy) / size;
      float2 dv = uv - float2(0.5f);
      float vig = clamp(dot(dv, dv) * 0.25f, 0.0f, 0.12f);
      float3 rgb = item.color.rgb * (1.0f - vig);
      float a = clamp(item.color.a + vig * 0.2f, 0.0f, 1.0f);
      return float4(rgb * a, a);
    }
    UiMaterial p;
    p.uv = (in.uv-item.bounds.xy)/size; p.local = in.uv-item.bounds.xy;
    p.size = size; p.base = item.color;
    p.theme = params[0].x; p.flags = params[0].y; p.edge = params[0].z; p.grain = params[0].w;
    p.time = params[1].x + as_type<float>(root.reserved.z); p.age = params[1].y < 0.0f ? 1.0f : max(0.0f, p.time - params[1].y); p.seed = params[1].z;
    p.scale = params[1].w; p.custom = params[2].x;
    return float4(ui_material(p) * item.color.a, item.color.a);
  }
  if (item.mode == 0 || item.mode == 6) {
    const device short4* glyph_atlas = item.mode == 6
        ? reinterpret_cast<const device short4*>(root.base + atlas_offset)
        : reinterpret_cast<const device short4*>(base + atlas_offset);
    float alpha = item.color.a * hb_gpu_draw(in.uv, item.location, glyph_atlas);
    return float4(item.color.rgb * alpha, alpha);
  }
  float2 uv = (in.uv-item.bounds.xy)/(item.bounds.zw-item.bounds.xy);
  if (item.mode == 2) {
    float2 p = uv*float2(item.width,item.height)-.5;
    int2 texel=int2(floor(p)); float2 weight=fract(p);
    float4 a=image_pixel(reinterpret_cast<const device short4*>(base + atlas_offset),texel,item.width,item.height);
    float4 b=image_pixel(reinterpret_cast<const device short4*>(base + atlas_offset),texel+int2(1,0),item.width,item.height);
    float4 c=image_pixel(reinterpret_cast<const device short4*>(base + atlas_offset),texel+int2(0,1),item.width,item.height);
    float4 d=image_pixel(reinterpret_cast<const device short4*>(base + atlas_offset),texel+int2(1,1),item.width,item.height);
    return mix(mix(a,b,weight.x),mix(c,d,weight.x),weight.y)*item.color.a;
  }
  return image_pixel(atlas,int2(uv*float2(item.width,item.height)),item.width,item.height)*item.color.a;
}

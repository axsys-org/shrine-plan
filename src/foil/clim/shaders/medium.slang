#include <NoGraphicsAPI/shader.slang>
#include "hb_gpu_fragment.slang.inc"

// All colors and output use premultiplied linear RGBA.
// Exact C-layout ABI matching clim/render.foil, clim/residency.foil, and medium.metal.

struct Item {
  float4 affine0;
  float4 affine1;
  float4 bounds;
  float4 color;
  uint location;
  uint mode;
  uint width;
  uint height;
};

struct Clip {
  float4 inverse0;
  float4 inverse1;
  float4 bounds;
};

struct Root {
  uint8_t* base;
  uint atlas_offset;
  uint clip_count;
  uint4 reserved;
  float2 viewport;
  float2 pad;
};

struct Scope {
  float4 affine0;
  float4 affine1;
  uint clip_count;
  uint shift_offset;
  uint fixed_clip_count;
  uint pad2;
};

GPU_ROOT(Root, root);

struct Varyings {
  float4 position : SV_Position;
  float2 uv : TEXCOORD0;
  nointerpolation uint primitive_offset : TEXCOORD1;
  nointerpolation uint scope_offset : TEXCOORD2;
};

[shader("vertex")]
Varyings medium_vertex(uint vid : SV_VertexID,
                       uint instance_id : SV_InstanceID,
                       uint start_instance : SV_StartInstanceLocation) {
  // Slang implements HLSL SV_InstanceID as 0-based relative to SV_StartInstanceLocation on
  // both Vulkan SPIR-V and Metal, so adding start_instance recovers the absolute instance index
  // needed by draw_uploaded_scopes(first_instance = run_s) on every backend.
  const uint instance = instance_id + start_instance;

  const bool scoped = root.reserved.y != 0u;
  const uint2 entry = scoped
      ? ((uint2*)(root.base + 48))[instance]
      : uint2(0u, 0u);
  const uint offset = scoped
      ? entry.x
      : (root.reserved.x != 0u ? ((uint*)(root.base + 48))[instance] : 0u);

  uint8_t* base = root.base + offset;
  Item item = *(Item*)(base + 48);

  if (scoped) {
    const Scope scope = *(Scope*)(root.base + entry.y);
    float3 x = item.affine0.xyz;
    float3 y = item.affine1.xyz;
    item.affine0.xyz = scope.affine0.x * x + scope.affine0.y * y
                      + float3(0.0f, 0.0f, scope.affine0.z);
    item.affine1.xyz = scope.affine1.x * x + scope.affine1.y * y
                      + float3(0.0f, 0.0f, scope.affine1.z);
    if (scope.shift_offset != 0u) {
      float4 xform = *(float4*)(root.base + scope.shift_offset);
      item.affine0.xyz = item.affine0.xyz * xform.x + float3(0.0f, 0.0f, xform.z);
      item.affine1.xyz = item.affine1.xyz * xform.y + float3(0.0f, 0.0f, xform.w);
    }
  }

  static const uint corners[6] = { 0u, 1u, 2u, 2u, 1u, 3u };
  uint corner = corners[vid % 6u];
  float2 uv = lerp(item.bounds.xy, item.bounds.zw,
                   float2(float(corner & 1u), float(corner >> 1u)));
  float2 local = (item.mode == 0u || item.mode == 6u) ? float2(uv.x, -uv.y) : uv;
  float2 pos = float2(dot(item.affine0.xyz, float3(local, 1.0f)),
                      dot(item.affine1.xyz, float3(local, 1.0f)));

  if (item.mode == 0u || item.mode == 6u) {
    float a = item.affine0.x, c = -item.affine0.y;
    float b = item.affine1.x, d = -item.affine1.y;
    float det = a * d - b * c;
    float4 inverse = float4(d, -c, -b, a) / det;
    // Grow in device coordinates and map the same displacement into the
    // coverage coordinates. This also works for reflection and shear.
    float2 center = float2(
        dot(item.affine0.xyz, float3((item.bounds.x + item.bounds.z) * 0.5f,
                                     -(item.bounds.y + item.bounds.w) * 0.5f, 1.0f)),
        dot(item.affine1.xyz, float3((item.bounds.x + item.bounds.z) * 0.5f,
                                     -(item.bounds.y + item.bounds.w) * 0.5f, 1.0f)));
    float2 delta = sign(pos - center);
    pos += delta;
    uv += float2(dot(inverse.xy, delta), dot(inverse.zw, delta));
  }

  Varyings out;
  out.position = float4(pos * 2.0f / root.viewport - 1.0f, 0.0f, 1.0f);
  out.uv = uv;
  out.primitive_offset = offset;
  out.scope_offset = scoped ? entry.y : 0u;
  return out;
}

float4 image_pixel(uint8_t* atlas_bytes, int2 p, uint width, uint height) {
  p = clamp(p, int2(0, 0), int2(int(width) - 1, int(height) - 1));
  uint rgba = ((uint*)atlas_bytes)[uint(p.y) * width + uint(p.x)];
  return float4(float(rgba & 255u),
                float((rgba >> 8u) & 255u),
                float((rgba >> 16u) & 255u),
                float((rgba >> 24u) & 255u)) / 255.0f;
}

// UI material ABI v1. Geometry and clipping remain authoritative on the CPU.
// Linear straight input colors; return straight RGB, caller applies alpha.
struct UiMaterial {
  float2 uv;
  float2 local;
  float2 size;
  float4 base;
  float scale, theme, flags, edge, grain, time, age, seed, custom;
};

// __MATERIAL_BEGIN__
float3 ui_material(UiMaterial p) {
  uint state = uint(p.flags);
  float3 color = p.base.rgb;
  bool pressed = (state & 2u) != 0u;
  float band = min(min(p.local.x, p.local.y), min(p.size.x - p.local.x, p.size.y - p.local.y));
  if (p.theme >= 1.0f) {
    float edge = band < 2.0f / max(p.scale, 1.0f) ? 1.0f : 0.0f;
    float light = (p.local.x < 2.0f || p.local.y < 2.0f) ? 1.0f : -1.0f;
    color += edge * light * (pressed ? -0.17f : 0.17f) * p.edge;
  }
  if (p.theme >= 2.0f) {
    float noise = frac(sin(dot(floor(p.local * p.grain), float2(12.9898f, 78.233f)) + p.seed) * 43758.5453f);
    color += (noise - 0.5f) * 0.045f;
    color *= 0.97f + 0.03f * cos(p.uv.y * 3.14159f);
    if ((state & 1024u) != 0u) color += 0.045f * sin(p.local.x * 0.05f - p.time * 2.0f);
  }
  float transition = p.theme < 1.0f ? 1.0f : smoothstep(0.0f, 0.12f, p.age);
  if (pressed) color *= 1.0f - 0.12f * transition;
  else if ((state & 8u) != 0u) color += 0.035f * transition;
  if ((state & 1u) != 0u) color = lerp(color, float3(0.58f, 0.58f, 0.58f), 0.25f);
  return clamp(color, 0.0f, 1.0f);
}
// __MATERIAL_END__

[shader("fragment")]
float4 medium_fragment(Varyings input) : SV_Target0 {
  uint8_t* base = root.base + input.primitive_offset;
  uint2 info = *(uint2*)(base + 8);
  const uint atlas_offset = info.x;
  const uint clip_count = info.y;
  float2 item_pos = input.position.xy;

  if (input.scope_offset != 0u) {
    uint8_t* scope_base = root.base + input.scope_offset;
    const Scope scope = *(Scope*)scope_base;
    const uint fixed_clips = scope.fixed_clip_count;
    for (uint i = 0u; i < fixed_clips; ++i) {
      Clip clip = ((Clip*)(scope_base + 48))[i];
      float2 p = float2(dot(clip.inverse0.xyz, float3(input.position.xy, 1.0f)),
                        dot(clip.inverse1.xyz, float3(input.position.xy, 1.0f)));
      if (any(p < clip.bounds.xy) || any(p >= clip.bounds.zw)) discard;
    }
    if (scope.shift_offset != 0u) {
      float4 xform = *(float4*)(root.base + scope.shift_offset);
      item_pos = (input.position.xy - xform.zw) / xform.xy;
    }
    float2 sp = item_pos - float2(scope.affine0.z, scope.affine1.z);
    float sa = scope.affine0.x, sb = scope.affine0.y, sc = scope.affine1.x, sd = scope.affine1.y;
    float sdet = sa * sd - sb * sc;
    if (abs(sdet) > 1e-6f) item_pos = float2(sd * sp.x - sb * sp.y, -sc * sp.x + sa * sp.y) / sdet;
    for (uint i = fixed_clips; i < scope.clip_count; ++i) {
      Clip clip = ((Clip*)(scope_base + 48))[i];
      float2 p = float2(dot(clip.inverse0.xyz, float3(item_pos, 1.0f)),
                        dot(clip.inverse1.xyz, float3(item_pos, 1.0f)));
      if (any(p < clip.bounds.xy) || any(p >= clip.bounds.zw)) discard;
    }
  }

  for (uint i = 0u; i < clip_count; ++i) {
    Clip clip = ((Clip*)(base + 128))[i];
    float2 p = float2(dot(clip.inverse0.xyz, float3(item_pos, 1.0f)),
                      dot(clip.inverse1.xyz, float3(item_pos, 1.0f)));
    if (any(p < clip.bounds.xy) || any(p >= clip.bounds.zw)) discard;
  }

  Item item = *(Item*)(base + 48);

  // Mode 3 is an isolated layer copied into GPU-only storage. Its pointer is
  // relocated with the frame arena; it never travels through PLAN/CPU pixels.
  uint8_t* atlas_bytes = (item.mode == 3u)
      ? *(uint8_t**)(base + 16)
      : (uint8_t*)(base + atlas_offset);

  if (item.mode == 5u) {
    float2 px = max(fwidth(input.uv), float2(0.00001f, 0.00001f));
    float2 distance = min(input.uv - item.bounds.xy, item.bounds.zw - input.uv) / px;
    float coverage = 1.0f - smoothstep(0.65f, 1.15f, min(distance.x, distance.y));
    return float4(item.color.rgb * item.color.a * coverage, item.color.a * coverage);
  }

  if (item.mode == 4u) {
    float4* params = (float4*)(base + atlas_offset);
    float2 size = max(item.bounds.zw - item.bounds.xy, float2(0.0001f, 0.0001f));
    float theme = params[0].x;
    if (theme >= 9.5f && theme < 10.5f) {
      // Theme 10: Architectural dot-grid canvas
      float2 local = input.uv - item.bounds.xy;
      float spacing = max(params[0].z, 4.0f);
      float rad = max(params[0].w, 0.4f);
      float strength = clamp(params[2].x, 0.0f, 1.0f);
      float2 cell = frac(local / spacing) - 0.5f;
      float dist = length(cell * spacing);
      float aa = max(length(fwidth(local)) * 0.5f, 0.35f);
      float dot_cov = 1.0f - smoothstep(rad - aa, rad + aa, dist);
      float3 dot_col = item.color.rgb * (1.0f - strength);
      float3 rgb = lerp(item.color.rgb, dot_col, dot_cov);
      return float4(rgb * item.color.a, item.color.a);
    }
    if (theme >= 10.5f && theme < 11.5f) {
      // Theme 11: Analytical SDF rounded card / pill / window with soft shadow & 1px border
      float2 local = input.uv - item.bounds.xy;
      float rad = max(params[0].z, 0.0f);
      float bw = max(params[0].w, 0.0f);
      float pad = max(params[1].w, 0.0f);
      float sh_blur = max(params[2].x, 0.0f);
      float sh_op = clamp(params[2].y, 0.0f, 1.0f);
      float bd_gray = clamp(params[2].z, 0.0f, 1.0f);
      float bd_alpha = clamp(params[2].w, 0.0f, 1.0f);
      float sh_y = params[3].x;
      float2 inner = max(size - float2(pad * 2.0f, pad * 2.0f), float2(1.0f, 1.0f));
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
      float3 fill_rgb = lerp(item.color.rgb, float3(bd_gray, bd_gray, bd_gray), bd_cov);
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
      if (out_a <= 0.0005f) discard;
      return float4(out_premul, out_a);
    }
    if (theme >= 11.5f && theme < 12.5f) {
      // Theme 12: Frosted light modal veil with gentle vignette
      float2 uv = (input.uv - item.bounds.xy) / size;
      float2 dv = uv - float2(0.5f, 0.5f);
      float vig = clamp(dot(dv, dv) * 0.25f, 0.0f, 0.12f);
      float3 rgb = item.color.rgb * (1.0f - vig);
      float a = clamp(item.color.a + vig * 0.2f, 0.0f, 1.0f);
      return float4(rgb * a, a);
    }
    UiMaterial p;
    p.uv = (input.uv - item.bounds.xy) / size;
    p.local = input.uv - item.bounds.xy;
    p.size = size;
    p.base = item.color;
    p.theme = params[0].x;
    p.flags = params[0].y;
    p.edge = params[0].z;
    p.grain = params[0].w;
    p.time = params[1].x + asfloat(root.reserved.z);
    p.age = params[1].y < 0.0f ? 1.0f : max(0.0f, p.time - params[1].y);
    p.seed = params[1].z;
    p.scale = params[1].w;
    p.custom = params[2].x;
    return float4(ui_material(p) * item.color.a, item.color.a);
  }

  if (item.mode == 0u || item.mode == 6u) {
    uint8_t* glyph_atlas_bytes = (item.mode == 6u)
        ? (root.base + atlas_offset)
        : (uint8_t*)(base + atlas_offset);
    g_hb_gpu_atlas = (uint2*)glyph_atlas_bytes;
    float alpha = item.color.a * hb_gpu_draw(input.uv, item.location);
    return float4(item.color.rgb * alpha, alpha);
  }

  float2 uv = (input.uv - item.bounds.xy) / (item.bounds.zw - item.bounds.xy);
  if (item.mode == 2u) {
    float2 p = uv * float2(float(item.width), float(item.height)) - 0.5f;
    int2 texel = int2(floor(p));
    float2 weight = frac(p);
    uint8_t* img = (uint8_t*)(base + atlas_offset);
    float4 a = image_pixel(img, texel, item.width, item.height);
    float4 b = image_pixel(img, texel + int2(1, 0), item.width, item.height);
    float4 c = image_pixel(img, texel + int2(0, 1), item.width, item.height);
    float4 d = image_pixel(img, texel + int2(1, 1), item.width, item.height);
    return lerp(lerp(a, b, weight.x), lerp(c, d, weight.x), weight.y) * item.color.a;
  }

  return image_pixel(atlas_bytes,
                     int2(uv * float2(float(item.width), float(item.height))),
                     item.width, item.height) * item.color.a;
}

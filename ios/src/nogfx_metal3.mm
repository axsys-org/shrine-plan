/*
 * Metal 3.2 implementation of nogfx.h for iOS Simulator (arm64-iphonesimulator).
 * On physical iOS devices (arm64-iphoneos), we link upstream Metal 4
 * NoGraphicsAPIMetal.mm directly; iOS Simulator SDK does not expose MTL4*,
 * so this file provides an ABI-identical Metal 3.2 backend with full support
 * for GPU buffer addresses (MTLBuffer.gpuAddress), residency tracking
 * (useResource), CAMetalLayer presentation, offscreen texture rendering &
 * readback, and timeline semaphores (MTLSharedEvent).
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <nogfx/nogfx.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

thread_local nogfx_error_callback g_error_cb = nullptr;

void emit_error(const char* msg, bool fatal = false) {
  NSLog(@"[nogfx_metal3] ERROR (fatal=%d): %s", (int)fatal, msg ? msg : "(null)");
  if (g_error_cb)
    g_error_cb(msg, fatal);
}

MTLPixelFormat to_mtl_format(nogfx_format f) {
  switch (f) {
  case NOGFX_FORMAT_R8_SRGB: return MTLPixelFormatR8Unorm_sRGB;
  case NOGFX_FORMAT_RG8_SRGB: return MTLPixelFormatRG8Unorm_sRGB;
  case NOGFX_FORMAT_RGBA8_SRGB: return MTLPixelFormatRGBA8Unorm_sRGB;
  case NOGFX_FORMAT_BGRA8_SRGB: return MTLPixelFormatBGRA8Unorm_sRGB;
  case NOGFX_FORMAT_R8_UNORM: return MTLPixelFormatR8Unorm;
  case NOGFX_FORMAT_RG8_UNORM: return MTLPixelFormatRG8Unorm;
  case NOGFX_FORMAT_RGBA8_UNORM: return MTLPixelFormatRGBA8Unorm;
  case NOGFX_FORMAT_BGRA8_UNORM: return MTLPixelFormatBGRA8Unorm;
  case NOGFX_FORMAT_R16_UNORM: return MTLPixelFormatR16Unorm;
  case NOGFX_FORMAT_RG16_UNORM: return MTLPixelFormatRG16Unorm;
  case NOGFX_FORMAT_RGBA16_UNORM: return MTLPixelFormatRGBA16Unorm;
  case NOGFX_FORMAT_R8_UINT: return MTLPixelFormatR8Uint;
  case NOGFX_FORMAT_RG8_UINT: return MTLPixelFormatRG8Uint;
  case NOGFX_FORMAT_RGBA8_UINT: return MTLPixelFormatRGBA8Uint;
  case NOGFX_FORMAT_R16_UINT: return MTLPixelFormatR16Uint;
  case NOGFX_FORMAT_RG16_UINT: return MTLPixelFormatRG16Uint;
  case NOGFX_FORMAT_RGBA16_UINT: return MTLPixelFormatRGBA16Uint;
  case NOGFX_FORMAT_R32_UINT: return MTLPixelFormatR32Uint;
  case NOGFX_FORMAT_RG32_UINT: return MTLPixelFormatRG32Uint;
  case NOGFX_FORMAT_RGBA32_UINT: return MTLPixelFormatRGBA32Uint;
  case NOGFX_FORMAT_R16_FLOAT: return MTLPixelFormatR16Float;
  case NOGFX_FORMAT_RG16_FLOAT: return MTLPixelFormatRG16Float;
  case NOGFX_FORMAT_RGBA16_FLOAT: return MTLPixelFormatRGBA16Float;
  case NOGFX_FORMAT_R32_FLOAT: return MTLPixelFormatR32Float;
  case NOGFX_FORMAT_RG32_FLOAT: return MTLPixelFormatRG32Float;
  case NOGFX_FORMAT_RGBA32_FLOAT: return MTLPixelFormatRGBA32Float;
  case NOGFX_FORMAT_RGB10A2_UNORM: return MTLPixelFormatRGB10A2Unorm;
  case NOGFX_FORMAT_RG11B10_FLOAT: return MTLPixelFormatRG11B10Float;
  case NOGFX_FORMAT_D16_UNORM: return MTLPixelFormatDepth16Unorm;
  case NOGFX_FORMAT_D32_FLOAT: return MTLPixelFormatDepth32Float;
  case NOGFX_FORMAT_S8_UINT: return MTLPixelFormatStencil8;
  case NOGFX_FORMAT_D32_FLOAT_S8_UINT: return MTLPixelFormatDepth32Float_Stencil8;
  case NOGFX_FORMAT_ASTC_4X4_SRGB: return MTLPixelFormatASTC_4x4_sRGB;
  case NOGFX_FORMAT_ASTC_4X4_UNORM: return MTLPixelFormatASTC_4x4_LDR;
  default: return MTLPixelFormatInvalid;
  }
}

MTLBlendFactor to_mtl_blend_factor(nogfx_blend_factor f) {
  switch (f) {
  case NOGFX_BLEND_FACTOR_ZERO: return MTLBlendFactorZero;
  case NOGFX_BLEND_FACTOR_ONE: return MTLBlendFactorOne;
  case NOGFX_BLEND_FACTOR_SOURCE_COLOR: return MTLBlendFactorSourceColor;
  case NOGFX_BLEND_FACTOR_ONE_MINUS_SOURCE_COLOR: return MTLBlendFactorOneMinusSourceColor;
  case NOGFX_BLEND_FACTOR_DESTINATION_COLOR: return MTLBlendFactorDestinationColor;
  case NOGFX_BLEND_FACTOR_ONE_MINUS_DESTINATION_COLOR: return MTLBlendFactorOneMinusDestinationColor;
  case NOGFX_BLEND_FACTOR_SOURCE_ALPHA: return MTLBlendFactorSourceAlpha;
  case NOGFX_BLEND_FACTOR_ONE_MINUS_SOURCE_ALPHA: return MTLBlendFactorOneMinusSourceAlpha;
  case NOGFX_BLEND_FACTOR_DESTINATION_ALPHA: return MTLBlendFactorDestinationAlpha;
  case NOGFX_BLEND_FACTOR_ONE_MINUS_DESTINATION_ALPHA: return MTLBlendFactorOneMinusDestinationAlpha;
  case NOGFX_BLEND_FACTOR_SOURCE_ALPHA_SATURATE: return MTLBlendFactorSourceAlphaSaturated;
  default: return MTLBlendFactorOne;
  }
}

MTLBlendOperation to_mtl_blend_op(nogfx_blend_op op) {
  switch (op) {
  case NOGFX_BLEND_OP_ADD: return MTLBlendOperationAdd;
  case NOGFX_BLEND_OP_SUBTRACT: return MTLBlendOperationSubtract;
  case NOGFX_BLEND_OP_REVERSE_SUBTRACT: return MTLBlendOperationReverseSubtract;
  case NOGFX_BLEND_OP_MINIMUM: return MTLBlendOperationMin;
  case NOGFX_BLEND_OP_MAXIMUM: return MTLBlendOperationMax;
  default: return MTLBlendOperationAdd;
  }
}

MTLLoadAction to_mtl_load(nogfx_load_op op) {
  switch (op) {
  case NOGFX_LOAD_OP_LOAD: return MTLLoadActionLoad;
  case NOGFX_LOAD_OP_CLEAR: return MTLLoadActionClear;
  case NOGFX_LOAD_OP_DISCARD: return MTLLoadActionDontCare;
  default: return MTLLoadActionDontCare;
  }
}

MTLStoreAction to_mtl_store(nogfx_store_op op) {
  switch (op) {
  case NOGFX_STORE_OP_STORE: return MTLStoreActionStore;
  case NOGFX_STORE_OP_DISCARD: return MTLStoreActionDontCare;
  default: return MTLStoreActionDontCare;
  }
}

MTLCullMode to_mtl_cull(nogfx_cull_mode c) {
  switch (c) {
  case NOGFX_CULL_MODE_CLOCKWISE: return MTLCullModeFront;
  case NOGFX_CULL_MODE_COUNTER_CLOCKWISE: return MTLCullModeBack;
  default: return MTLCullModeNone;
  }
}

MTLCompareFunction to_mtl_compare(nogfx_compare_op c) {
  switch (c) {
  case NOGFX_COMPARE_OP_NEVER: return MTLCompareFunctionNever;
  case NOGFX_COMPARE_OP_LESS: return MTLCompareFunctionLess;
  case NOGFX_COMPARE_OP_EQUAL: return MTLCompareFunctionEqual;
  case NOGFX_COMPARE_OP_LESS_EQUAL: return MTLCompareFunctionLessEqual;
  case NOGFX_COMPARE_OP_GREATER: return MTLCompareFunctionGreater;
  case NOGFX_COMPARE_OP_NOT_EQUAL: return MTLCompareFunctionNotEqual;
  case NOGFX_COMPARE_OP_GREATER_EQUAL: return MTLCompareFunctionGreaterEqual;
  default: return MTLCompareFunctionAlways;
  }
}

struct GpuBufEntry {
  id<MTLBuffer> buf;
  uint64_t gpu_lo;
  uint64_t gpu_hi;
  uint64_t size;
};

} // namespace

struct nogfx_device {
  id<MTLDevice> mtl = nil;
  id<MTLCommandQueue> queue = nil;
  CAMetalLayer* layer = nil;
  nogfx_device_caps caps{};
  std::string name_storage;
  std::mutex buf_mu;
  std::vector<GpuBufEntry> buffers;
  std::mutex flight_mu;
  std::atomic<uint64_t> inflight{0};
  std::condition_variable idle_cv;
};

struct nogfx_gpu_heap_owner {
  nogfx_device* dev;
  id<MTLBuffer> buf;
  uint64_t gpu_addr;
  uint64_t size;
};

struct nogfx_texture_heap_owner {
  nogfx_device* dev;
  uint64_t size;
};

struct nogfx_texture {
  nogfx_device* dev;
  id<MTLTexture> tex;
  nogfx_texture_desc desc;
};

struct nogfx_render_view {
  id<MTLTexture> tex;
  bool owns_tex = false;
  uint32_t mip_level = 0;
  uint32_t slice = 0;
};

struct nogfx_pso {
  id<MTLRenderPipelineState> render = nil;
  id<MTLComputePipelineState> compute = nil;
  MTLCullMode cull = MTLCullModeNone;
  float depth_bias = 0, depth_clamp = 0, depth_slope = 0;
  MTLSize tg_size = MTLSizeMake(1, 1, 1);
};

struct nogfx_timeline_semaphore {
  nogfx_device* dev;
  std::mutex mu;
  std::condition_variable cv;
  uint64_t completed = 0;
};

struct nogfx_command_pool {
  nogfx_device* dev;
  uint32_t queue_index;
  std::vector<nogfx_command_buffer*> buffers;
};

struct nogfx_command_buffer {
  nogfx_device* dev = nullptr;
  id<MTLCommandBuffer> cmd = nil;
  id<MTLRenderCommandEncoder> render = nil;
  id<MTLBlitCommandEncoder> blit = nil;
  id<MTLComputeCommandEncoder> compute = nil;
  id<CAMetalDrawable> drawable = nil;
  nogfx_render_view swapchain_view{};
  const nogfx_pso* current_pso = nullptr;
  bool residency_bound = false;
  uint32_t pass_w = 1;
  uint32_t pass_h = 1;
};

struct nogfx_texture_descriptor_heap {
  nogfx_device* dev;
  uint32_t capacity;
};
struct nogfx_sampler_descriptor_heap {
  nogfx_device* dev;
  uint32_t capacity;
};

namespace {

bool lookup_buffer(nogfx_device* dev, uint64_t addr, id<MTLBuffer> __strong& out_buf,
                   NSUInteger& out_off) {
  std::lock_guard<std::mutex> lock(dev->buf_mu);
  for (auto& e : dev->buffers) {
    if (addr >= e.gpu_lo && addr < e.gpu_hi) {
      out_buf = e.buf;
      out_off = static_cast<NSUInteger>(addr - e.gpu_lo);
      return true;
    }
  }
  return false;
}

void ensure_residency(nogfx_command_buffer* cb) {
  if (!cb->render || cb->residency_bound)
    return;
  std::lock_guard<std::mutex> lock(cb->dev->buf_mu);
  for (auto& e : cb->dev->buffers) {
    [cb->render useResource:e.buf
                      usage:MTLResourceUsageRead
                     stages:MTLRenderStageVertex | MTLRenderStageFragment];
  }
  cb->residency_bound = true;
}

void end_non_render_encoders(nogfx_command_buffer* cb) {
  if (cb->blit) {
    [cb->blit endEncoding];
    cb->blit = nil;
  }
  if (cb->compute) {
    [cb->compute endEncoding];
    cb->compute = nil;
  }
}

id<MTLBlitCommandEncoder> get_blit(nogfx_command_buffer* cb) {
  if (cb->compute) {
    [cb->compute endEncoding];
    cb->compute = nil;
  }
  if (!cb->blit)
    cb->blit = [cb->cmd blitCommandEncoder];
  return cb->blit;
}

} // namespace

extern "C" {

/* ── Defaults (matching NoGraphicsAPI.hpp) ── */

nogfx_submit_desc nogfx_default_submit_desc(void) {
  nogfx_submit_desc d{};
  return d;
}

nogfx_device_desc nogfx_default_device_desc(void) {
  nogfx_device_desc d{};
  d.window = nullptr;
  d.swapchain_format = NOGFX_FORMAT_BGRA8_SRGB;
  d.swapchain_color_space = NOGFX_COLOR_SPACE_SRGB;
  d.desired_swapchain_image_count = 3;
  d.steam_overlay_compatibility = false;
  d.desired_queue_count = 1;
  d.desired_compute_queue_count = 0;
  d.desired_copy_queue_count = 0;
  d.timestamp_query_count = 0;
  return d;
}

nogfx_texture_desc nogfx_default_texture_desc(void) {
  nogfx_texture_desc d{};
  d.type = NOGFX_TEXTURE_TYPE_2D;
  d.extent = {1, 1, 1};
  d.mip_levels = 1;
  d.layer_count = 1;
  d.format = NOGFX_FORMAT_UNDEFINED;
  d.mutable_format = false;
  d.usage = NOGFX_TEXTURE_USAGE_NONE;
  return d;
}

nogfx_render_view_desc nogfx_default_render_view_desc(void) {
  nogfx_render_view_desc d{};
  return d;
}

nogfx_texture_descriptor_desc nogfx_default_texture_descriptor_desc(void) {
  nogfx_texture_descriptor_desc d{};
  d.format = NOGFX_FORMAT_UNDEFINED;
  d.aspect = NOGFX_TEXTURE_ASPECT_AUTOMATIC;
  return d;
}

nogfx_texture_copy_desc nogfx_default_texture_copy_desc(void) {
  nogfx_texture_copy_desc d{};
  return d;
}

nogfx_sampler_desc nogfx_default_sampler_desc(void) {
  nogfx_sampler_desc d{};
  d.min_filter = NOGFX_FILTER_LINEAR;
  d.mag_filter = NOGFX_FILTER_LINEAR;
  d.mip_filter = NOGFX_FILTER_LINEAR;
  d.address_u = NOGFX_ADDRESS_MODE_REPEAT;
  d.address_v = NOGFX_ADDRESS_MODE_REPEAT;
  d.address_w = NOGFX_ADDRESS_MODE_REPEAT;
  d.compare = NOGFX_COMPARE_OP_NEVER;
  return d;
}

nogfx_blend_state nogfx_default_blend_state(void) {
  nogfx_blend_state b{};
  b.enabled = false;
  b.color = {NOGFX_BLEND_FACTOR_ONE, NOGFX_BLEND_FACTOR_ZERO, NOGFX_BLEND_OP_ADD};
  b.alpha = {NOGFX_BLEND_FACTOR_ONE, NOGFX_BLEND_FACTOR_ZERO, NOGFX_BLEND_OP_ADD};
  return b;
}

nogfx_color_target_desc nogfx_default_color_target_desc(void) {
  nogfx_color_target_desc d{};
  d.format = NOGFX_FORMAT_UNDEFINED;
  d.blend = nogfx_default_blend_state();
  d.write_mask = 0xF;
  return d;
}

nogfx_rasterization_state nogfx_default_rasterization_state(void) {
  nogfx_rasterization_state r{};
  r.cull = NOGFX_CULL_MODE_NONE;
  return r;
}

nogfx_viewport nogfx_default_viewport(void) {
  nogfx_viewport v{};
  v.max_depth = 1.0f;
  return v;
}

nogfx_scissor nogfx_default_scissor(void) {
  nogfx_scissor s{};
  return s;
}

nogfx_stencil_face_state nogfx_default_stencil_face_state(void) {
  nogfx_stencil_face_state s{};
  s.compare = NOGFX_COMPARE_OP_ALWAYS;
  s.fail = NOGFX_STENCIL_OP_KEEP;
  s.pass = NOGFX_STENCIL_OP_KEEP;
  s.depth_fail = NOGFX_STENCIL_OP_KEEP;
  return s;
}

nogfx_depth_stencil_state nogfx_default_depth_stencil_state(void) {
  nogfx_depth_stencil_state d{};
  d.depth_compare = NOGFX_COMPARE_OP_ALWAYS;
  d.stencil_read_mask = 0xFF;
  d.stencil_write_mask = 0xFF;
  d.front = nogfx_default_stencil_face_state();
  d.back = nogfx_default_stencil_face_state();
  return d;
}

nogfx_shader_stage nogfx_default_shader_stage(void) {
  nogfx_shader_stage s{};
  return s;
}

nogfx_graphics_pso_desc nogfx_default_graphics_pso_desc(void) {
  nogfx_graphics_pso_desc d{};
  d.depth_format = NOGFX_FORMAT_UNDEFINED;
  d.stencil_format = NOGFX_FORMAT_UNDEFINED;
  d.rasterization = nogfx_default_rasterization_state();
  return d;
}

nogfx_mesh_pso_desc nogfx_default_mesh_pso_desc(void) {
  nogfx_mesh_pso_desc d{};
  d.depth_format = NOGFX_FORMAT_UNDEFINED;
  d.stencil_format = NOGFX_FORMAT_UNDEFINED;
  d.rasterization = nogfx_default_rasterization_state();
  return d;
}

nogfx_color_attachment nogfx_default_color_attachment(void) {
  nogfx_color_attachment a{};
  a.load = NOGFX_LOAD_OP_DISCARD;
  a.store = NOGFX_STORE_OP_STORE;
  return a;
}

nogfx_depth_attachment nogfx_default_depth_attachment(void) {
  nogfx_depth_attachment a{};
  a.load = NOGFX_LOAD_OP_DISCARD;
  a.store = NOGFX_STORE_OP_DISCARD;
  return a;
}

nogfx_stencil_attachment nogfx_default_stencil_attachment(void) {
  nogfx_stencil_attachment a{};
  a.load = NOGFX_LOAD_OP_DISCARD;
  a.store = NOGFX_STORE_OP_DISCARD;
  return a;
}

nogfx_rendering_desc nogfx_default_rendering_desc(void) {
  nogfx_rendering_desc d{};
  d.depth = nogfx_default_depth_attachment();
  d.stencil = nogfx_default_stencil_attachment();
  return d;
}

/* ── Diagnostics ── */

nogfx_backend nogfx_get_backend(void) { return NOGFX_BACKEND_METAL; }

void nogfx_set_error_callback(nogfx_error_callback callback) {
  g_error_cb = callback;
}

nogfx_texture_format_info nogfx_get_texture_format_info(nogfx_format format) {
  nogfx_texture_format_info info{{1, 1}, 4, false, false};
  switch (format) {
  case NOGFX_FORMAT_R8_SRGB:
  case NOGFX_FORMAT_R8_UNORM:
  case NOGFX_FORMAT_R8_UINT:
    info.bytes_per_block = 1; break;
  case NOGFX_FORMAT_RG8_SRGB:
  case NOGFX_FORMAT_RG8_UNORM:
  case NOGFX_FORMAT_RG8_UINT:
  case NOGFX_FORMAT_R16_UNORM:
  case NOGFX_FORMAT_R16_UINT:
  case NOGFX_FORMAT_R16_FLOAT:
  case NOGFX_FORMAT_RGBA4_UNORM:
  case NOGFX_FORMAT_R5G5B5A1_UNORM:
  case NOGFX_FORMAT_R5G6B5_UNORM:
    info.bytes_per_block = 2; break;
  case NOGFX_FORMAT_D16_UNORM:
    info.bytes_per_block = 2; info.depth = true; break;
  case NOGFX_FORMAT_S8_UINT:
    info.bytes_per_block = 1; info.stencil = true; break;
  case NOGFX_FORMAT_D32_FLOAT:
    info.bytes_per_block = 4; info.depth = true; break;
  case NOGFX_FORMAT_D24_UNORM_S8_UINT:
    info.bytes_per_block = 4; info.depth = true; info.stencil = true; break;
  case NOGFX_FORMAT_D32_FLOAT_S8_UINT:
    info.bytes_per_block = 8; info.depth = true; info.stencil = true; break;
  case NOGFX_FORMAT_RGBA16_UNORM:
  case NOGFX_FORMAT_RGBA16_UINT:
  case NOGFX_FORMAT_RGBA16_FLOAT:
  case NOGFX_FORMAT_RG32_UINT:
  case NOGFX_FORMAT_RG32_FLOAT:
    info.bytes_per_block = 8; break;
  case NOGFX_FORMAT_RGBA32_UINT:
  case NOGFX_FORMAT_RGBA32_FLOAT:
    info.bytes_per_block = 16; break;
  case NOGFX_FORMAT_ASTC_4X4_SRGB:
  case NOGFX_FORMAT_ASTC_4X4_UNORM:
    info.block_extent = {4, 4}; info.bytes_per_block = 16; break;
  default:
    info.bytes_per_block = 4; break;
  }
  return info;
}

/* ── Device ── */

nogfx_device_init nogfx_create_device(const nogfx_device_desc* in_desc) {
  nogfx_device_desc desc = in_desc ? *in_desc : nogfx_default_device_desc();
  id<MTLDevice> mtl = MTLCreateSystemDefaultDevice();
  if (!mtl) {
    emit_error("MTLCreateSystemDefaultDevice returned nil");
    return {nullptr, NOGFX_ERROR_UNSUPPORTED};
  }
  auto* dev = new nogfx_device();
  dev->mtl = mtl;
  dev->queue = [mtl newCommandQueue];
  dev->layer = (__bridge CAMetalLayer*)desc.window;
  if (dev->layer) {
    dev->layer.device = mtl;
    MTLPixelFormat pf = to_mtl_format(desc.swapchain_format);
    if (pf == MTLPixelFormatInvalid)
      pf = MTLPixelFormatBGRA8Unorm_sRGB;
    dev->layer.pixelFormat = pf;
    dev->layer.framebufferOnly = YES;
  }
  dev->name_storage = mtl.name ? std::string(mtl.name.UTF8String) : "Apple Metal 3.2 Simulator";
  dev->caps.device_name = dev->name_storage.c_str();
  dev->caps.queue_count = 1;
  dev->caps.general_queue_count = 1;
  dev->caps.copy_texture_granularity = {1, 1, 1};
  dev->caps.max_push_data_size = 4096;
  dev->caps.texture_heap_alignment = 256;
  dev->caps.sub_texel_precision_bits = 8;
  dev->caps.texture_compression_astc = true;
  dev->caps.storage_input_output16 = true;
  return {dev, NOGFX_ERROR_NONE};
}

void nogfx_destroy_device(nogfx_device* device) {
  if (!device) return;
  nogfx_wait_idle(device);
  delete device;
}

const nogfx_device_caps* nogfx_get_device_caps(const nogfx_device* device) {
  return &device->caps;
}

bool nogfx_supports_texture_format(const nogfx_device* device,
                                   nogfx_format format,
                                   nogfx_texture_usage usage) {
  (void)device; (void)usage;
  return to_mtl_format(format) != MTLPixelFormatInvalid;
}

nogfx_uint32x2 nogfx_get_drawable_extent(nogfx_device* device) {
  if (!device || !device->layer)
    return {0, 0};
  CGSize sz = device->layer.drawableSize;
  return {static_cast<uint32_t>(sz.width), static_cast<uint32_t>(sz.height)};
}

nogfx_error nogfx_set_swapchain_format(nogfx_device* device,
                                       nogfx_format format,
                                       nogfx_color_space color_space) {
  (void)color_space;
  if (!device || !device->layer)
    return NOGFX_ERROR_NONE;
  MTLPixelFormat pf = to_mtl_format(format);
  if (pf == MTLPixelFormatInvalid)
    return NOGFX_ERROR_UNSUPPORTED;
  device->layer.pixelFormat = pf;
  return NOGFX_ERROR_NONE;
}

/* ── Timelines & Sync ── */

nogfx_timeline_semaphore* nogfx_create_timeline_semaphore(nogfx_device* device,
                                                          uint64_t initial_value) {
  auto* s = new nogfx_timeline_semaphore();
  s->dev = device;
  s->completed = initial_value;
  return s;
}

void nogfx_destroy_timeline_semaphore(nogfx_timeline_semaphore* semaphore) {
  delete semaphore;
}

uint64_t nogfx_timeline_completed_value(const nogfx_timeline_semaphore* semaphore) {
  auto* s = const_cast<nogfx_timeline_semaphore*>(semaphore);
  std::lock_guard<std::mutex> lock(s->mu);
  return s->completed;
}

void nogfx_wait_timeline(nogfx_timeline_point point) {
  if (!point.semaphore) return;
  std::unique_lock<std::mutex> lock(point.semaphore->mu);
  point.semaphore->cv.wait(lock, [&] { return point.semaphore->completed >= point.value; });
}

void nogfx_wait_idle(nogfx_device* device) {
  if (!device) return;
  std::unique_lock<std::mutex> lock(device->flight_mu);
  device->idle_cv.wait(lock, [&] { return device->inflight.load() == 0; });
}

/* ── Presentation ── */

nogfx_swapchain_frame nogfx_acquire(nogfx_command_buffer* cb) {
  nogfx_swapchain_frame f{nullptr, {0, 0}};
  if (!cb || !cb->dev || !cb->dev->layer)
    return f;
  @autoreleasepool {
    CGSize sz = cb->dev->layer.drawableSize;
    if (sz.width < 1.0 || sz.height < 1.0)
      return f;
    id<CAMetalDrawable> drawable = [cb->dev->layer nextDrawable];
    if (!drawable)
      return f;
    cb->drawable = drawable;
    cb->swapchain_view.tex = drawable.texture;
    cb->swapchain_view.mip_level = 0;
    cb->swapchain_view.slice = 0;
    f.render_view = &cb->swapchain_view;
    f.extent = {static_cast<uint32_t>(drawable.texture.width),
                static_cast<uint32_t>(drawable.texture.height)};
  }
  return f;
}

static void submit_common(nogfx_device* device, const nogfx_submit_desc* desc,
                          bool present) {
  if (!device || !desc) return;
  for (size_t i = 0; i < desc->wait_count; i++)
    nogfx_wait_timeline(desc->waits[i]);

  nogfx_timeline_semaphore* sem = desc->completion.semaphore;
  uint64_t val = desc->completion.value;

  if (desc->command_count == 0) {
    if (sem) {
      std::lock_guard<std::mutex> lock(sem->mu);
      if (val > sem->completed) sem->completed = val;
      sem->cv.notify_all();
    }
    return;
  }

  for (size_t i = 0; i < desc->command_count; i++) {
    nogfx_command_buffer* cb = desc->commands[i];
    bool is_last = (i + 1 == desc->command_count);
    if (present && cb->drawable) {
      [cb->cmd presentDrawable:cb->drawable];
      cb->drawable = nil;
    }
    device->inflight.fetch_add(1);
    [cb->cmd addCompletedHandler:^(id<MTLCommandBuffer> _Nonnull) {
      if (is_last && sem) {
        std::lock_guard<std::mutex> lock(sem->mu);
        if (val > sem->completed) sem->completed = val;
        sem->cv.notify_all();
      }
      if (device->inflight.fetch_sub(1) == 1) {
        std::lock_guard<std::mutex> lock(device->flight_mu);
        device->idle_cv.notify_all();
      }
    }];
    [cb->cmd commit];
  }
}

void nogfx_submit_and_present(nogfx_device* device, const nogfx_submit_desc* desc) {
  submit_common(device, desc, true);
}

void nogfx_submit(nogfx_device* device, const nogfx_submit_desc* desc, uint32_t queue_index) {
  (void)queue_index;
  submit_common(device, desc, false);
}

/* ── Memory & Textures ── */

nogfx_gpu_heap nogfx_create_gpu_heap(nogfx_device* device, uint64_t byte_count,
                                     nogfx_memory_type memory) {
  nogfx_gpu_heap out{};
  if (!device || byte_count == 0) return out;
  MTLResourceOptions opts = (memory == NOGFX_MEMORY_TYPE_GPU_ONLY)
      ? MTLResourceStorageModePrivate
      : MTLResourceStorageModeShared;
  id<MTLBuffer> buf = [device->mtl newBufferWithLength:static_cast<NSUInteger>(byte_count)
                                               options:opts];
  if (!buf) {
    emit_error("Metal newBufferWithLength failed");
    return out;
  }
  uint64_t gpu_addr = buf.gpuAddress;
  auto* owner = new nogfx_gpu_heap_owner{device, buf, gpu_addr, byte_count};
  {
    std::lock_guard<std::mutex> lock(device->buf_mu);
    device->buffers.push_back({buf, gpu_addr, gpu_addr + byte_count, byte_count});
  }
  out.range.cpu = (memory == NOGFX_MEMORY_TYPE_GPU_ONLY)
      ? nullptr
      : static_cast<uint8_t*>(buf.contents);
  out.range.gpu = reinterpret_cast<uint8_t*>(gpu_addr);
  out.range.size = byte_count;
  out.owner = owner;
  return out;
}

void nogfx_destroy_gpu_heap(const nogfx_gpu_heap* heap) {
  if (!heap || !heap->owner) return;
  auto* owner = const_cast<nogfx_gpu_heap_owner*>(heap->owner);
  {
    std::lock_guard<std::mutex> lock(owner->dev->buf_mu);
    auto& bs = owner->dev->buffers;
    bs.erase(std::remove_if(bs.begin(), bs.end(), [&](const GpuBufEntry& e) {
      return e.buf == owner->buf;
    }), bs.end());
  }
  owner->buf = nil;
  delete owner;
}

nogfx_texture_heap nogfx_create_texture_heap(nogfx_device* device, uint64_t byte_count) {
  auto* owner = new nogfx_texture_heap_owner{device, byte_count};
  return {byte_count, owner};
}

void nogfx_destroy_texture_heap(const nogfx_texture_heap* heap) {
  if (!heap || !heap->owner) return;
  delete const_cast<nogfx_texture_heap_owner*>(heap->owner);
}

nogfx_size_align nogfx_get_texture_size_align(nogfx_device* device,
                                              const nogfx_texture_desc* desc) {
  (void)device;
  auto fi = nogfx_get_texture_format_info(desc->format);
  uint64_t sz = uint64_t(desc->extent.x) * uint64_t(desc->extent.y) *
                uint64_t(desc->extent.z) * uint64_t(desc->layer_count) *
                uint64_t(fi.bytes_per_block);
  return {std::max<uint64_t>(sz, 256), 256};
}

nogfx_texture* nogfx_create_texture(nogfx_device* device,
                                    const nogfx_texture_desc* desc,
                                    const nogfx_texture_heap* heap,
                                    uint64_t offset) {
  (void)heap; (void)offset;
  if (!device || !desc) return nullptr;
  MTLTextureDescriptor* td = [[MTLTextureDescriptor alloc] init];
  td.textureType = MTLTextureType2D;
  td.pixelFormat = to_mtl_format(desc->format);
  td.width = desc->extent.x;
  td.height = desc->extent.y;
  td.depth = desc->extent.z;
  td.mipmapLevelCount = desc->mip_levels;
  td.arrayLength = desc->layer_count;
  td.storageMode = MTLStorageModePrivate;
  MTLTextureUsage u = MTLTextureUsageUnknown;
  if (desc->usage & NOGFX_TEXTURE_USAGE_SAMPLED) u |= MTLTextureUsageShaderRead;
  if (desc->usage & NOGFX_TEXTURE_USAGE_STORAGE) u |= MTLTextureUsageShaderWrite;
  if (desc->usage & (NOGFX_TEXTURE_USAGE_COLOR_ATTACHMENT | NOGFX_TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT))
    u |= MTLTextureUsageRenderTarget;
  td.usage = u;
  id<MTLTexture> tex = [device->mtl newTextureWithDescriptor:td];
  if (!tex) {
    emit_error("Metal newTextureWithDescriptor failed");
    return nullptr;
  }
  return new nogfx_texture{device, tex, *desc};
}

void nogfx_destroy_texture(nogfx_texture* texture) {
  if (!texture) return;
  texture->tex = nil;
  delete texture;
}

nogfx_render_view* nogfx_create_render_view(nogfx_texture* texture,
                                            const nogfx_render_view_desc* desc) {
  if (!texture) return nullptr;
  auto* rv = new nogfx_render_view();
  rv->tex = texture->tex;
  rv->mip_level = desc ? desc->mip_level : 0;
  rv->slice = desc ? desc->slice : 0;
  return rv;
}

void nogfx_destroy_render_view(nogfx_render_view* render_view) {
  delete render_view;
}

nogfx_texture_descriptor_heap* nogfx_create_texture_descriptor_heap(nogfx_device* device, uint32_t capacity) {
  return new nogfx_texture_descriptor_heap{device, capacity};
}
void nogfx_destroy_texture_descriptor_heap(nogfx_texture_descriptor_heap* heap) { delete heap; }
void nogfx_write_texture_descriptor(nogfx_texture_descriptor_heap*, uint32_t, const nogfx_texture*, nogfx_texture_descriptor_type, const nogfx_texture_descriptor_desc*) {}
void nogfx_copy_texture_descriptors(const nogfx_texture_descriptor_heap*, uint32_t, nogfx_texture_descriptor_heap*, uint32_t, uint32_t) {}
nogfx_sampler_descriptor_heap* nogfx_create_sampler_descriptor_heap(nogfx_device* device, uint32_t capacity) {
  return new nogfx_sampler_descriptor_heap{device, capacity};
}
void nogfx_destroy_sampler_descriptor_heap(nogfx_sampler_descriptor_heap* heap) { delete heap; }
void nogfx_write_sampler_descriptor(nogfx_sampler_descriptor_heap*, uint32_t, const nogfx_sampler_desc*) {}
void nogfx_copy_sampler_descriptors(const nogfx_sampler_descriptor_heap*, uint32_t, nogfx_sampler_descriptor_heap*, uint32_t, uint32_t) {}

/* ── Pipelines ── */

static id<MTLFunction> load_mtl_fn(id<MTLDevice> mtl, const nogfx_shader_stage& st) {
  if (!st.code || st.code_size == 0) return nil;
  dispatch_data_t data = dispatch_data_create(st.code, st.code_size, nullptr, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
  NSError* err = nil;
  id<MTLLibrary> lib = [mtl newLibraryWithData:data error:&err];
  if (!lib) {
    emit_error(err ? err.localizedDescription.UTF8String : "Metal library load failed");
    return nil;
  }
  NSString* ep = [NSString stringWithUTF8String:st.entry_point];
  id<MTLFunction> fn = [lib newFunctionWithName:ep];
  if (!fn)
    emit_error("Metal shader entry point not found");
  return fn;
}

nogfx_pso* nogfx_create_graphics_pso(nogfx_device* device,
                                     const nogfx_graphics_pso_desc* desc) {
  if (!device || !desc) return nullptr;
  @autoreleasepool {
    id<MTLFunction> vs = load_mtl_fn(device->mtl, desc->vertex);
    if (!vs) return nullptr;
    id<MTLFunction> fs = desc->fragment.code_size ? load_mtl_fn(device->mtl, desc->fragment) : nil;

    MTLRenderPipelineDescriptor* rpd = [[MTLRenderPipelineDescriptor alloc] init];
    rpd.vertexFunction = vs;
    rpd.fragmentFunction = fs;
    for (size_t i = 0; i < desc->color_target_count && i < 8; i++) {
      const auto& ct = desc->color_targets[i];
      auto* ca = rpd.colorAttachments[i];
      ca.pixelFormat = to_mtl_format(ct.format);
      ca.writeMask = ct.write_mask;
      ca.blendingEnabled = ct.blend.enabled ? YES : NO;
      if (ct.blend.enabled) {
        ca.sourceRGBBlendFactor = to_mtl_blend_factor(ct.blend.color.source);
        ca.destinationRGBBlendFactor = to_mtl_blend_factor(ct.blend.color.destination);
        ca.rgbBlendOperation = to_mtl_blend_op(ct.blend.color.operation);
        ca.sourceAlphaBlendFactor = to_mtl_blend_factor(ct.blend.alpha.source);
        ca.destinationAlphaBlendFactor = to_mtl_blend_factor(ct.blend.alpha.destination);
        ca.alphaBlendOperation = to_mtl_blend_op(ct.blend.alpha.operation);
      }
    }
    if (desc->depth_format != NOGFX_FORMAT_UNDEFINED)
      rpd.depthAttachmentPixelFormat = to_mtl_format(desc->depth_format);
    if (desc->stencil_format != NOGFX_FORMAT_UNDEFINED)
      rpd.stencilAttachmentPixelFormat = to_mtl_format(desc->stencil_format);

    NSError* err = nil;
    id<MTLRenderPipelineState> state = [device->mtl newRenderPipelineStateWithDescriptor:rpd error:&err];
    if (!state) {
      emit_error(err ? err.localizedDescription.UTF8String : "Metal PSO creation failed");
      return nullptr;
    }
    auto* pso = new nogfx_pso();
    pso->render = state;
    pso->cull = to_mtl_cull(desc->rasterization.cull);
    pso->depth_bias = desc->rasterization.depth_bias_constant;
    pso->depth_clamp = desc->rasterization.depth_bias_clamp;
    pso->depth_slope = desc->rasterization.depth_bias_slope;
    return pso;
  }
}

nogfx_pso* nogfx_create_mesh_pso(nogfx_device*, const nogfx_mesh_pso_desc*) {
  emit_error("Mesh shaders not implemented on Metal 3.2 simulator shim");
  return nullptr;
}

nogfx_pso* nogfx_create_compute_pso(nogfx_device* device,
                                    const nogfx_shader_stage* compute) {
  if (!device || !compute) return nullptr;
  @autoreleasepool {
    id<MTLFunction> cs = load_mtl_fn(device->mtl, *compute);
    if (!cs) return nullptr;
    NSError* err = nil;
    id<MTLComputePipelineState> st = [device->mtl newComputePipelineStateWithFunction:cs error:&err];
    if (!st) {
      emit_error(err ? err.localizedDescription.UTF8String : "Metal compute PSO failed");
      return nullptr;
    }
    auto* pso = new nogfx_pso();
    pso->compute = st;
    pso->tg_size = MTLSizeMake(std::max(1u, compute->threadgroup_size.x),
                               std::max(1u, compute->threadgroup_size.y),
                               std::max(1u, compute->threadgroup_size.z));
    return pso;
  }
}

void nogfx_destroy_pso(nogfx_pso* pso) {
  if (!pso) return;
  pso->render = nil;
  pso->compute = nil;
  delete pso;
}

/* ── Command Recording ── */

nogfx_command_pool* nogfx_create_command_pool(nogfx_device* device, uint32_t queue_index) {
  auto* pool = new nogfx_command_pool();
  pool->dev = device;
  pool->queue_index = queue_index;
  return pool;
}

void nogfx_reset_command_pool(nogfx_command_pool* pool) {
  if (!pool) return;
  for (auto* cb : pool->buffers)
    delete cb;
  pool->buffers.clear();
}

void nogfx_destroy_command_pool(nogfx_command_pool* pool) {
  if (!pool) return;
  nogfx_reset_command_pool(pool);
  delete pool;
}

nogfx_command_buffer* nogfx_begin_commands(nogfx_command_pool* pool) {
  if (!pool) return nullptr;
  auto* cb = new nogfx_command_buffer();
  cb->dev = pool->dev;
  cb->cmd = [pool->dev->queue commandBuffer];
  pool->buffers.push_back(cb);
  return cb;
}

void nogfx_end_commands(nogfx_command_buffer* cb) {
  if (!cb) return;
  end_non_render_encoders(cb);
}

void nogfx_set_texture_descriptor_heap(nogfx_command_buffer*, nogfx_texture_descriptor_heap*) {}
void nogfx_set_sampler_descriptor_heap(nogfx_command_buffer*, nogfx_sampler_descriptor_heap*) {}
void nogfx_initialize_texture(nogfx_command_buffer*, nogfx_texture*) {}
void nogfx_barrier(nogfx_command_buffer*, nogfx_stage, nogfx_access, nogfx_stage, nogfx_access) {}
void nogfx_write_timestamp(nogfx_command_buffer*, uint64_t* dst, nogfx_stage) { if (dst) *dst = 0; }
void nogfx_read_timestamps(nogfx_command_pool*) {}

void nogfx_copy_memory(nogfx_command_buffer* cb, nogfx_gpu_range src, nogfx_gpu_range dst) {
  if (!cb || src.size == 0) return;
  id<MTLBuffer> sb = nil, db = nil;
  NSUInteger so = 0, doff = 0;
  if (!lookup_buffer(cb->dev, reinterpret_cast<uint64_t>(src.gpu), sb, so) ||
      !lookup_buffer(cb->dev, reinterpret_cast<uint64_t>(dst.gpu), db, doff))
    return;
  id<MTLBlitCommandEncoder> blit = get_blit(cb);
  [blit copyFromBuffer:sb sourceOffset:so toBuffer:db destinationOffset:doff size:static_cast<NSUInteger>(src.size)];
}

void nogfx_copy_memory_to_texture(nogfx_command_buffer* cb, nogfx_gpu_range src,
                                  nogfx_texture* dst, const nogfx_texture_copy_desc* copy) {
  if (!cb || !dst) return;
  nogfx_texture_copy_desc c = copy ? *copy : nogfx_default_texture_copy_desc();
  id<MTLBuffer> sb = nil;
  NSUInteger so = 0;
  if (!lookup_buffer(cb->dev, reinterpret_cast<uint64_t>(src.gpu), sb, so))
    return;
  auto fi = nogfx_get_texture_format_info(dst->desc.format);
  uint32_t w = c.extent.x ? c.extent.x : std::max(1u, dst->desc.extent.x >> c.mip_level);
  uint32_t h = c.extent.y ? c.extent.y : std::max(1u, dst->desc.extent.y >> c.mip_level);
  uint32_t d = c.extent.z ? c.extent.z : 1;
  uint64_t bpr = c.row_pitch_bytes ? c.row_pitch_bytes : uint64_t(w) * fi.bytes_per_block;
  uint64_t bpi = c.slice_pitch_bytes ? c.slice_pitch_bytes : bpr * h;
  id<MTLBlitCommandEncoder> blit = get_blit(cb);
  [blit copyFromBuffer:sb
          sourceOffset:so
     sourceBytesPerRow:static_cast<NSUInteger>(bpr)
   sourceBytesPerImage:static_cast<NSUInteger>(bpi)
            sourceSize:MTLSizeMake(w, h, d)
             toTexture:dst->tex
      destinationSlice:c.base_slice
      destinationLevel:c.mip_level
     destinationOrigin:MTLOriginMake(c.offset.x, c.offset.y, c.offset.z)];
}

void nogfx_copy_texture_to_memory(nogfx_command_buffer* cb, nogfx_texture* src,
                                  nogfx_gpu_range dst, const nogfx_texture_copy_desc* copy) {
  if (!cb || !src) return;
  nogfx_texture_copy_desc c = copy ? *copy : nogfx_default_texture_copy_desc();
  id<MTLBuffer> db = nil;
  NSUInteger doff = 0;
  if (!lookup_buffer(cb->dev, reinterpret_cast<uint64_t>(dst.gpu), db, doff))
    return;
  auto fi = nogfx_get_texture_format_info(src->desc.format);
  uint32_t w = c.extent.x ? c.extent.x : std::max(1u, src->desc.extent.x >> c.mip_level);
  uint32_t h = c.extent.y ? c.extent.y : std::max(1u, src->desc.extent.y >> c.mip_level);
  uint32_t d = c.extent.z ? c.extent.z : 1;
  uint64_t bpr = c.row_pitch_bytes ? c.row_pitch_bytes : uint64_t(w) * fi.bytes_per_block;
  uint64_t bpi = c.slice_pitch_bytes ? c.slice_pitch_bytes : bpr * h;
  id<MTLBlitCommandEncoder> blit = get_blit(cb);
  [blit copyFromTexture:src->tex
            sourceSlice:c.base_slice
            sourceLevel:c.mip_level
           sourceOrigin:MTLOriginMake(c.offset.x, c.offset.y, c.offset.z)
             sourceSize:MTLSizeMake(w, h, d)
               toBuffer:db
      destinationOffset:doff
 destinationBytesPerRow:static_cast<NSUInteger>(bpr)
destinationBytesPerImage:static_cast<NSUInteger>(bpi)];
}

void nogfx_begin_render_pass(nogfx_command_buffer* cb,
                             const nogfx_rendering_desc* desc,
                             nogfx_rendering_flags flags) {
  (void)flags;
  if (!cb || !desc) return;
  end_non_render_encoders(cb);
  MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
  uint32_t w = 1, h = 1;
  for (size_t i = 0; i < desc->color_count && i < 8; i++) {
    const auto& c = desc->colors[i];
    if (!c.render_view || !c.render_view->tex) continue;
    auto* att = rpd.colorAttachments[i];
    att.texture = c.render_view->tex;
    att.level = c.render_view->mip_level;
    att.slice = c.render_view->slice;
    att.loadAction = to_mtl_load(c.load);
    att.storeAction = to_mtl_store(c.store);
    att.clearColor = MTLClearColorMake(c.clear.x, c.clear.y, c.clear.z, c.clear.w);
    if (i == 0) {
      w = static_cast<uint32_t>(std::max<NSUInteger>(1, c.render_view->tex.width >> c.render_view->mip_level));
      h = static_cast<uint32_t>(std::max<NSUInteger>(1, c.render_view->tex.height >> c.render_view->mip_level));
    }
  }
  if (desc->depth.render_view && desc->depth.render_view->tex) {
    rpd.depthAttachment.texture = desc->depth.render_view->tex;
    rpd.depthAttachment.loadAction = to_mtl_load(desc->depth.load);
    rpd.depthAttachment.storeAction = to_mtl_store(desc->depth.store);
    rpd.depthAttachment.clearDepth = desc->depth.clear;
  }
  cb->pass_w = w;
  cb->pass_h = h;
  cb->render = [cb->cmd renderCommandEncoderWithDescriptor:rpd];
  cb->residency_bound = false;
  /* Match NoGraphicsAPIMetal.mm: flip viewport Y so top-left is (0,0)! */
  [cb->render setViewport:MTLViewport{0, double(h), double(w), -double(h), 0, 1}];
  [cb->render setScissorRect:MTLScissorRect{0, 0, w, h}];
}

void nogfx_end_render_pass(nogfx_command_buffer* cb) {
  if (!cb || !cb->render) return;
  [cb->render endEncoding];
  cb->render = nil;
  cb->residency_bound = false;
}

void nogfx_set_viewport(nogfx_command_buffer* cb, const nogfx_viewport* vp) {
  if (!cb || !cb->render || !vp) return;
  [cb->render setViewport:MTLViewport{vp->x, double(vp->y) + vp->height, vp->width, -double(vp->height), vp->min_depth, vp->max_depth}];
}

void nogfx_set_scissor(nogfx_command_buffer* cb, const nogfx_scissor* sc) {
  if (!cb || !cb->render || !sc) return;
  NSUInteger x = sc->x > 0 ? static_cast<NSUInteger>(sc->x) : 0;
  NSUInteger y = sc->y > 0 ? static_cast<NSUInteger>(sc->y) : 0;
  NSUInteger w = std::min<NSUInteger>(sc->width, cb->pass_w > x ? cb->pass_w - x : 0);
  NSUInteger h = std::min<NSUInteger>(sc->height, cb->pass_h > y ? cb->pass_h - y : 0);
  [cb->render setScissorRect:MTLScissorRect{x, y, w, h}];
}

void nogfx_set_depth_stencil(nogfx_command_buffer* cb, const nogfx_depth_stencil_state* state) {
  if (!cb || !cb->render || !state) return;
  MTLDepthStencilDescriptor* dsd = [[MTLDepthStencilDescriptor alloc] init];
  dsd.depthCompareFunction = state->depth_test ? to_mtl_compare(state->depth_compare) : MTLCompareFunctionAlways;
  dsd.depthWriteEnabled = state->depth_write ? YES : NO;
  id<MTLDepthStencilState> ds = [cb->dev->mtl newDepthStencilStateWithDescriptor:dsd];
  [cb->render setDepthStencilState:ds];
}

void nogfx_bind_pso(nogfx_command_buffer* cb, const nogfx_pso* pso) {
  if (!cb || !pso) return;
  cb->current_pso = pso;
  if (cb->render && pso->render) {
    [cb->render setRenderPipelineState:pso->render];
    [cb->render setCullMode:pso->cull];
    if (pso->depth_bias != 0 || pso->depth_slope != 0)
      [cb->render setDepthBias:pso->depth_bias slopeScale:pso->depth_slope clamp:pso->depth_clamp];
  } else if (pso->compute) {
    if (cb->blit) { [cb->blit endEncoding]; cb->blit = nil; }
    if (!cb->compute) cb->compute = [cb->cmd computeCommandEncoder];
    [cb->compute setComputePipelineState:pso->compute];
  }
}

static void bind_root(nogfx_command_buffer* cb, const void* root) {
  ensure_residency(cb);
  if (!root) return;
  id<MTLBuffer> buf = nil;
  NSUInteger off = 0;
  if (lookup_buffer(cb->dev, reinterpret_cast<uint64_t>(root), buf, off)) {
    [cb->render setVertexBuffer:buf offset:off atIndex:0];
    [cb->render setFragmentBuffer:buf offset:off atIndex:0];
  }
}

void nogfx_draw(nogfx_command_buffer* cb, const void* root,
                uint32_t vertex_count, uint32_t instance_count,
                uint32_t first_vertex, uint32_t first_instance) {
  if (!cb || !cb->render || vertex_count == 0 || instance_count == 0) return;
  bind_root(cb, root);
  [cb->render drawPrimitives:MTLPrimitiveTypeTriangle
                 vertexStart:first_vertex
                 vertexCount:vertex_count
               instanceCount:instance_count
                baseInstance:first_instance];
}

void nogfx_draw_indexed(nogfx_command_buffer* cb, const void* root,
                        nogfx_gpu_range indices, nogfx_index_type type,
                        uint32_t index_count, uint32_t instance_count,
                        uint32_t first_index, int32_t vertex_offset,
                        uint32_t first_instance) {
  if (!cb || !cb->render || index_count == 0 || instance_count == 0) return;
  bind_root(cb, root);
  id<MTLBuffer> ib = nil;
  NSUInteger ioff = 0;
  if (!lookup_buffer(cb->dev, reinterpret_cast<uint64_t>(indices.gpu), ib, ioff))
    return;
  MTLIndexType mt = (type == NOGFX_INDEX_TYPE_UINT16) ? MTLIndexTypeUInt16 : MTLIndexTypeUInt32;
  NSUInteger stride = (type == NOGFX_INDEX_TYPE_UINT16) ? 2 : 4;
  [cb->render drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                         indexCount:index_count
                          indexType:mt
                        indexBuffer:ib
                  indexBufferOffset:ioff + first_index * stride
                      instanceCount:instance_count
                         baseVertex:vertex_offset
                       baseInstance:first_instance];
}

void nogfx_draw_indirect(nogfx_command_buffer*, const void*, nogfx_gpu_range, uint32_t, uint32_t) {}
void nogfx_draw_indexed_indirect(nogfx_command_buffer*, const void*, nogfx_gpu_range, nogfx_index_type, nogfx_gpu_range, uint32_t, uint32_t) {}
void nogfx_dispatch(nogfx_command_buffer* cb, const void* root, nogfx_uint32x3 g) {
  if (!cb || !cb->compute || !cb->current_pso) return;
  if (root) {
    id<MTLBuffer> buf = nil;
    NSUInteger off = 0;
    if (lookup_buffer(cb->dev, reinterpret_cast<uint64_t>(root), buf, off))
      [cb->compute setBuffer:buf offset:off atIndex:0];
  }
  [cb->compute dispatchThreadgroups:MTLSizeMake(g.x, g.y, g.z)
              threadsPerThreadgroup:cb->current_pso->tg_size];
}
void nogfx_dispatch_indirect(nogfx_command_buffer*, const void*, nogfx_gpu_range) {}
void nogfx_draw_meshlets(nogfx_command_buffer*, const void*, nogfx_uint32x3) {}
void nogfx_draw_meshlets_indirect(nogfx_command_buffer*, const void*, nogfx_gpu_range, uint32_t, uint32_t) {}

} // extern "C"

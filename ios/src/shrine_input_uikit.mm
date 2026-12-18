#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <QuartzCore/CAMetalLayer.h>
#include <mach/mach_time.h>
#include <pthread.h>

#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>
#include <shrine/input.h>
#include <shrine/input_sdl.h>
#include "shrine_uikit_bridge.h"

namespace {

pthread_t g_vm_thread = 0;
bool g_vm_thread_set = false;

std::mutex g_mu;
void* g_metal_layer = nullptr;
float g_width_pt = 393.0f;
float g_height_pt = 852.0f;
float g_scale = 3.0f;
float g_safe_top = 54.0f;
float g_safe_right = 0.0f;
float g_safe_bottom = 34.0f;
float g_safe_left = 0.0f;
shrine_keyboard_callback g_kb_cb = nullptr;

uint64_t now_ns() {
  static mach_timebase_info_data_t tb = {0, 0};
  if (tb.denom == 0)
    mach_timebase_info(&tb);
  uint64_t t = mach_absolute_time();
  return (uint64_t)((__uint128_t)t * tb.numer / tb.denom);
}

struct QueuedEvent {
  si_event ev;
  std::string str_a;
  std::string str_b;
};

} // namespace

struct SDL_Window {
  uint32_t id;
  void* layer;
};

struct si_host {
  std::mutex q_mu;
  std::deque<QueuedEvent> queue;
  std::vector<si_event> out_batch;
  std::vector<std::string> batch_strings;
  uint64_t seq = 1;
  uint64_t next_surface = 1;
  si_surface attached_surface = 0;
  SDL_Window* attached_window = nullptr;
  si_session active_session = 1;
  uint64_t text_epoch = 1;
  uint64_t text_rev = 0;
  int failed = 0;
};

namespace {
si_host* g_active_host = nullptr;

extern "C" void er_gfx_wake(void) __attribute__((weak));

inline void wake_vm_thread() {
  if (er_gfx_wake)
    er_gfx_wake();
}

void push_event_locked(si_host* h, QueuedEvent&& qe) {
  qe.ev.surface = h->attached_surface ? h->attached_surface : 1;
  qe.ev.time_ns = now_ns();
  /* Coalesce consecutive SI_UPDATE scroll events on the same axis/momentum
   * so 120-240Hz UIKit touch / display-link samples merge cleanly into 1 step. */
  if (qe.ev.kind == SI_EV_SCROLL && qe.ev.as.scroll.phase == SI_UPDATE &&
      !h->queue.empty()) {
    auto& back = h->queue.back();
    if (back.ev.kind == SI_EV_SCROLL &&
        back.ev.as.scroll.phase == SI_UPDATE &&
        back.ev.as.scroll.momentum == qe.ev.as.scroll.momentum &&
        back.ev.as.scroll.modifiers == qe.ev.as.scroll.modifiers &&
        back.ev.as.scroll.unit == qe.ev.as.scroll.unit) {
      back.ev.as.scroll.delta.x += qe.ev.as.scroll.delta.x;
      back.ev.as.scroll.delta.y += qe.ev.as.scroll.delta.y;
      back.ev.as.scroll.position = qe.ev.as.scroll.position;
      back.ev.time_ns = qe.ev.time_ns;
      return;
    }
  }
  qe.ev.seq = h->seq++;
  h->queue.push_back(std::move(qe));
}
} // namespace

extern "C" {

extern void ng_set_render_thread(void) __attribute__((weak));

void shrine_ios_set_vm_thread(void) {
  g_vm_thread = pthread_self();
  g_vm_thread_set = true;
  if (ng_set_render_thread)
    ng_set_render_thread();
}

int shrine_ios_is_vm_thread(void) {
  if (!g_vm_thread_set)
    return pthread_main_np();
  return pthread_equal(pthread_self(), g_vm_thread) ? 1 : 0;
}

void shrine_uikit_bind_metal_layer(void* ca_metal_layer, float width_pt,
                                   float height_pt, float scale,
                                   float safe_top, float safe_right,
                                   float safe_bottom, float safe_left) {
  std::lock_guard<std::mutex> lock(g_mu);
  g_metal_layer = ca_metal_layer;
  g_width_pt = width_pt;
  g_height_pt = height_pt;
  g_scale = scale;
  g_safe_top = safe_top;
  g_safe_right = safe_right;
  g_safe_bottom = safe_bottom;
  g_safe_left = safe_left;
}

void shrine_uikit_update_metrics(float width_pt, float height_pt, float scale,
                                 float safe_top, float safe_right,
                                 float safe_bottom, float safe_left) {
  si_host* h = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    g_width_pt = width_pt;
    g_height_pt = height_pt;
    g_scale = scale;
    g_safe_top = safe_top;
    g_safe_right = safe_right;
    g_safe_bottom = safe_bottom;
    g_safe_left = safe_left;
    h = g_active_host;
  }
  if (h) {
    {
      std::lock_guard<std::mutex> ql(h->q_mu);
      QueuedEvent qe{};
      qe.ev.kind = SI_EV_SURFACE;
      qe.ev.as.surface.kind = SI_SURFACE_RESIZE;
      qe.ev.as.surface.width = width_pt;
      qe.ev.as.surface.height = height_pt;
      qe.ev.as.surface.scale = scale;
      qe.ev.as.surface.inset_top = safe_top;
      qe.ev.as.surface.inset_right = safe_right;
      qe.ev.as.surface.inset_bottom = safe_bottom;
      qe.ev.as.surface.inset_left = safe_left;
      push_event_locked(h, std::move(qe));
    }
    wake_vm_thread();
  }
}

void shrine_uikit_set_keyboard_callback(shrine_keyboard_callback cb) {
  std::lock_guard<std::mutex> lock(g_mu);
  g_kb_cb = cb;
}

void shrine_uikit_push_pointer(uint64_t pointer_id, uint32_t kind,
                               uint32_t phase, uint32_t buttons,
                               uint32_t changed_button, uint32_t modifiers,
                               float x, float y) {
  si_host* h = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    h = g_active_host;
  }
  if (!h)
    return;
  {
    std::lock_guard<std::mutex> ql(h->q_mu);
    QueuedEvent qe{};
    qe.ev.kind = SI_EV_POINTER;
    qe.ev.as.pointer.id = pointer_id;
    qe.ev.as.pointer.kind = kind;
    qe.ev.as.pointer.phase = phase;
    qe.ev.as.pointer.buttons = buttons;
    qe.ev.as.pointer.changed_button = changed_button;
    qe.ev.as.pointer.modifiers = modifiers;
    qe.ev.as.pointer.valid = 0;
    qe.ev.as.pointer.position.x = x;
    qe.ev.as.pointer.position.y = y;
    push_event_locked(h, std::move(qe));
  }
  wake_vm_thread();
}

void shrine_uikit_push_scroll(float x, float y, float dx, float dy,
                              uint32_t phase, uint32_t momentum,
                              uint32_t modifiers) {
  si_host* h = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    h = g_active_host;
  }
  if (!h)
    return;
  {
    std::lock_guard<std::mutex> ql(h->q_mu);
    QueuedEvent qe{};
    qe.ev.kind = SI_EV_SCROLL;
    qe.ev.as.scroll.position.x = x;
    qe.ev.as.scroll.position.y = y;
    qe.ev.as.scroll.delta.x = dx;
    qe.ev.as.scroll.delta.y = dy;
    qe.ev.as.scroll.unit = SI_POINTS;
    qe.ev.as.scroll.phase = phase;
    qe.ev.as.scroll.momentum = momentum;
    qe.ev.as.scroll.modifiers = modifiers;
    push_event_locked(h, std::move(qe));
  }
  wake_vm_thread();
}

void shrine_uikit_push_gesture(uint64_t gesture_id, uint32_t kind,
                               uint32_t phase, uint32_t modifiers,
                               float cx, float cy, float tx, float ty,
                               float scale, float rotation) {
  si_host* h = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    h = g_active_host;
  }
  if (!h)
    return;
  {
    std::lock_guard<std::mutex> ql(h->q_mu);
    QueuedEvent qe{};
    qe.ev.kind = SI_EV_GESTURE;
    qe.ev.as.gesture.id = gesture_id;
    qe.ev.as.gesture.kind = kind;
    qe.ev.as.gesture.phase = phase;
    qe.ev.as.gesture.modifiers = modifiers;
    qe.ev.as.gesture.center.x = cx;
    qe.ev.as.gesture.center.y = cy;
    qe.ev.as.gesture.translate.x = tx;
    qe.ev.as.gesture.translate.y = ty;
    qe.ev.as.gesture.scale = scale;
    qe.ev.as.gesture.rotation = rotation;
    push_event_locked(h, std::move(qe));
  }
  wake_vm_thread();
}

void shrine_uikit_push_key(uint32_t hid_usage, uint32_t logical,
                           uint32_t phase, uint32_t modifiers) {
  si_host* h = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    h = g_active_host;
  }
  if (!h)
    return;
  {
    std::lock_guard<std::mutex> ql(h->q_mu);
    QueuedEvent qe{};
    qe.ev.kind = SI_EV_KEY;
    qe.ev.as.key.physical = (7u << 16) | (hid_usage & 0xffffu);
    qe.ev.as.key.logical = logical;
    qe.ev.as.key.phase = phase;
    qe.ev.as.key.modifiers = modifiers;
    qe.ev.as.key.flags = 0;
    push_event_locked(h, std::move(qe));
  }
  wake_vm_thread();
}

void shrine_uikit_push_text_commit(const char* utf8, size_t len) {
  si_host* h = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    h = g_active_host;
  }
  if (!h || !utf8 || len == 0)
    return;
  {
    std::lock_guard<std::mutex> ql(h->q_mu);
    QueuedEvent qe{};
    qe.str_a.assign(utf8, len);
    qe.ev.kind = SI_EV_TEXT;
    qe.ev.as.text.session = h->active_session;
    qe.ev.as.text.epoch = h->text_epoch;
    qe.ev.as.text.before = h->text_rev;
    qe.ev.as.text.after = ++h->text_rev;
    qe.ev.as.text.kind = SI_TEXT_REPLACE;
    qe.ev.as.text.action = 0;
    qe.ev.as.text.modifiers = 0;
    qe.ev.as.text.range = si_no_range();
    qe.ev.as.text.selection = si_no_range();
    push_event_locked(h, std::move(qe));
  }
  wake_vm_thread();
}

void shrine_uikit_push_surface_focus(bool focused) {
  si_host* h = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    h = g_active_host;
  }
  if (!h)
    return;
  {
    std::lock_guard<std::mutex> ql(h->q_mu);
    QueuedEvent qe{};
    qe.ev.kind = SI_EV_SURFACE;
    qe.ev.as.surface.kind = SI_SURFACE_FOCUS;
    qe.ev.as.surface.value = focused ? 1 : 0;
    push_event_locked(h, std::move(qe));
  }
  wake_vm_thread();
}

/* ── SDL3 shim functions used by enki-three/pkg/nogfx/src/bridge.cpp ── */

bool SDL_IsMainThread(void) { return shrine_ios_is_vm_thread() != 0; }
SDL_InitFlags SDL_WasInit(SDL_InitFlags flags) { return flags; }
bool SDL_InitSubSystem(SDL_InitFlags flags) { (void)flags; return true; }
const char* SDL_GetCurrentVideoDriver(void) { return "uikit"; }
const char* SDL_GetError(void) { return ""; }
uint64_t SDL_GetTicksNS(void) { return now_ns(); }

SDL_Window* SDL_CreateWindow(const char* title, int w, int h,
                             SDL_WindowFlags flags) {
  (void)title;
  (void)w;
  (void)h;
  (void)flags;
  std::lock_guard<std::mutex> lock(g_mu);
  auto* win = new SDL_Window();
  win->id = 1;
  win->layer = g_metal_layer;
  return win;
}

void SDL_DestroyWindow(SDL_Window* window) { delete window; }
SDL_WindowID SDL_GetWindowID(SDL_Window* window) {
  return window ? window->id : 0;
}
SDL_Window* SDL_GetWindowFromEvent(const SDL_Event* event) {
  (void)event;
  return nullptr;
}
bool SDL_PollEvent(SDL_Event* event) {
  (void)event;
  return false;
}
int SDL_PeepEvents(SDL_Event* events, int numevents, SDL_EventAction action,
                   uint32_t minType, uint32_t maxType) {
  (void)events;
  (void)numevents;
  (void)action;
  (void)minType;
  (void)maxType;
  return 0;
}

SDL_MetalView SDL_Metal_CreateView(SDL_Window* window) {
  return window ? window->layer : nullptr;
}
void* SDL_Metal_GetLayer(SDL_MetalView view) { return view; }
void SDL_Metal_DestroyView(SDL_MetalView view) { (void)view; }

/* ── shrine/input_sdl.h & shrine/input.h implementation ── */

si_host* si_sdl_create(uint32_t flags) {
  (void)flags;
  auto* h = new si_host();
  std::lock_guard<std::mutex> lock(g_mu);
  g_active_host = h;
  return h;
}

void si_sdl_destroy(si_host* h) {
  if (!h)
    return;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_active_host == h)
      g_active_host = nullptr;
  }
  delete h;
}

si_surface si_sdl_attach(si_host* h, SDL_Window* window) {
  if (!h || !window)
    return 0;
  std::lock_guard<std::mutex> ql(h->q_mu);
  if (h->attached_window == window && h->attached_surface != 0)
    return h->attached_surface;
  h->attached_window = window;
  h->attached_surface = h->next_surface++;
  float w, ht, sc, st, sr, sb, sl;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    w = g_width_pt;
    ht = g_height_pt;
    sc = g_scale;
    st = g_safe_top;
    sr = g_safe_right;
    sb = g_safe_bottom;
    sl = g_safe_left;
  }
  QueuedEvent qe{};
  qe.ev.kind = SI_EV_SURFACE;
  qe.ev.as.surface.kind = SI_SURFACE_RESIZE;
  qe.ev.as.surface.width = w;
  qe.ev.as.surface.height = ht;
  qe.ev.as.surface.scale = sc;
  qe.ev.as.surface.inset_top = st;
  qe.ev.as.surface.inset_right = sr;
  qe.ev.as.surface.inset_bottom = sb;
  qe.ev.as.surface.inset_left = sl;
  push_event_locked(h, std::move(qe));
  return h->attached_surface;
}

void si_sdl_detach(si_host* h, si_surface s) {
  if (!h)
    return;
  std::lock_guard<std::mutex> ql(h->q_mu);
  if (h->attached_surface == s) {
    h->attached_surface = 0;
    h->attached_window = nullptr;
  }
}

SDL_Window* si_sdl_window(const si_host* h, si_surface s) {
  if (!h || h->attached_surface != s)
    return nullptr;
  return h->attached_window;
}

si_surface si_sdl_surface(const si_host* h, SDL_Window* window) {
  if (!h || h->attached_window != window)
    return 0;
  return h->attached_surface;
}

int si_sdl_feed(si_host* h, const SDL_Event* event) {
  (void)h;
  (void)event;
  return 0;
}

int si_sdl_failed(const si_host* h) { return h ? h->failed : 0; }

si_batch si_poll(si_host* h) {
  si_batch b{nullptr, 0};
  if (!h)
    return b;
  std::lock_guard<std::mutex> ql(h->q_mu);
  h->out_batch.clear();
  h->batch_strings.clear();
  h->batch_strings.reserve(h->queue.size() * 2);
  h->out_batch.reserve(h->queue.size());
  for (auto& qe : h->queue) {
    si_event e = qe.ev;
    if (e.kind == SI_EV_TEXT) {
      h->batch_strings.push_back(qe.str_a);
      const auto& s = h->batch_strings.back();
      e.as.text.text.ptr = s.data();
      e.as.text.text.len = s.size();
    } else if (e.kind == SI_EV_CLIPBOARD) {
      h->batch_strings.push_back(qe.str_a);
      const auto& m = h->batch_strings.back();
      h->batch_strings.push_back(qe.str_b);
      const auto& d = h->batch_strings.back();
      e.as.clipboard.mime.ptr = m.data();
      e.as.clipboard.mime.len = m.size();
      e.as.clipboard.bytes.ptr = d.data();
      e.as.clipboard.bytes.len = d.size();
    }
    h->out_batch.push_back(e);
  }
  b.events = h->out_batch.data();
  b.count = h->out_batch.size();
  return b;
}

void si_consume(si_host* h, size_t count) {
  if (!h || count == 0)
    return;
  std::lock_guard<std::mutex> ql(h->q_mu);
  size_t n = count < h->queue.size() ? count : h->queue.size();
  h->queue.erase(h->queue.begin(), h->queue.begin() + n);
  h->out_batch.clear();
  h->batch_strings.clear();
}

void si_capture(si_host* h, si_surface s, si_pointer p, int enabled) {
  (void)h; (void)s; (void)p; (void)enabled;
}
void si_raw_pointer(si_host* h, si_surface s, int enabled) {
  (void)h; (void)s; (void)enabled;
}
void si_cursor(si_host* h, si_surface s, uint32_t cursor) {
  (void)h; (void)s; (void)cursor;
}

int si_text_open(si_host* h, si_surface s, const si_text_state* state) {
  (void)s;
  if (!h || !state)
    return SI_INVALID;
  std::lock_guard<std::mutex> ql(h->q_mu);
  h->active_session = state->id;
  h->text_epoch = state->epoch;
  h->text_rev = state->revision;
  return SI_OK;
}

void si_text_close(si_host* h, si_surface s, si_session id) {
  (void)h; (void)s; (void)id;
}

int si_text_ack(si_host* h, si_surface s, si_session id, uint64_t epoch,
                uint64_t revision) {
  (void)h; (void)s; (void)id; (void)epoch; (void)revision;
  return SI_OK;
}

int si_text_layout(si_host* h, si_surface s, const si_text_geometry* geometry) {
  (void)h; (void)s; (void)geometry;
  return SI_OK;
}

void si_text_keyboard(si_host* h, si_surface s, int visible) {
  (void)h; (void)s;
  shrine_keyboard_callback cb = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    cb = g_kb_cb;
  }
  if (cb) {
    bool vis = (visible != 0);
    dispatch_async(dispatch_get_main_queue(), ^{
      cb(vis);
    });
  }
}

int si_clipboard_read(si_host* h, si_surface s, uint64_t request,
                      si_text mime) {
  (void)s;
  if (!h)
    return SI_INVALID;
  std::string mime_s(mime.ptr ? mime.ptr : "text/plain", mime.len);
  dispatch_async(dispatch_get_main_queue(), ^{
    NSString* str = [UIPasteboard generalPasteboard].string;
    const char* utf8 = str ? str.UTF8String : "";
    std::lock_guard<std::mutex> ql(h->q_mu);
    QueuedEvent qe{};
    qe.ev.kind = SI_EV_CLIPBOARD;
    qe.ev.as.clipboard.request = request;
    qe.ev.as.clipboard.status = SI_OK;
    qe.str_a = mime_s;
    qe.str_b = utf8 ? utf8 : "";
    push_event_locked(h, std::move(qe));
  });
  return SI_OK;
}

int si_clipboard_write(si_host* h, si_surface s, uint64_t request, si_text mime,
                       si_text bytes) {
  (void)s;
  if (!h)
    return SI_INVALID;
  std::string mime_s(mime.ptr ? mime.ptr : "text/plain", mime.len);
  std::string data_s(bytes.ptr ? bytes.ptr : "", bytes.len);
  dispatch_async(dispatch_get_main_queue(), ^{
    NSString* str = [[NSString alloc] initWithBytes:data_s.data()
                                             length:data_s.size()
                                           encoding:NSUTF8StringEncoding];
    if (str)
      [UIPasteboard generalPasteboard].string = str;
    std::lock_guard<std::mutex> ql(h->q_mu);
    QueuedEvent qe{};
    qe.ev.kind = SI_EV_CLIPBOARD;
    qe.ev.as.clipboard.request = request;
    qe.ev.as.clipboard.status = SI_OK;
    qe.str_a = mime_s;
    push_event_locked(h, std::move(qe));
  });
  return SI_OK;
}

} // extern "C"

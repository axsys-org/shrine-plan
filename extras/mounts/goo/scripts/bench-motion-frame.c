// Diagnostic preload: match the last SDL input consumed by an application frame
// to presentation feedback without reading back pixels during the input burst.
#define _GNU_SOURCE
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <vulkan/vulkan.h>

extern void petafab_trace_present(void *, void *, uint64_t);
static uint64_t seq;
static int x, y, held, wheels, offset;
static FILE *log_file;
static void *display, *surface;
static uint64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static void observe(const SDL_Event *e) {
  switch (e->type) {
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
    if (e->button.button == SDL_BUTTON_LEFT) {
      held = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
      x = (int)e->button.x;
      y = (int)e->button.y;
    }
    break;
  case SDL_EVENT_MOUSE_MOTION:
    x = (int)e->motion.x;
    y = (int)e->motion.y;
    break;
  case SDL_EVENT_MOUSE_WHEEL:
    wheels++;
    offset -= (int)e->wheel.y;
    break;
  }
}
#define REAL(name)                                                             \
  static __typeof__(name) *impl;                                               \
  if (!impl)                                                                   \
  impl = dlsym(RTLD_NEXT, #name)
bool SDL_PollEvent(SDL_Event *e) {
  REAL(SDL_PollEvent);
  bool ok = impl(e);
  if (ok && e)
    observe(e);
  return ok;
}
bool SDL_WaitEventTimeout(SDL_Event *e, Sint32 ms) {
  REAL(SDL_WaitEventTimeout);
  bool ok = impl(e, ms);
  if (ok && e)
    observe(e);
  return ok;
}
int SDL_PeepEvents(SDL_Event *events, int count, SDL_EventAction action,
                   Uint32 min, Uint32 max) {
  REAL(SDL_PeepEvents);
  int n = impl(events, count, action, min, max);
  if (events && action == SDL_GETEVENT)
    for (int i = 0; i < n; i++)
      observe(&events[i]);
  return n;
}
VKAPI_ATTR VkResult VKAPI_CALL vkQueuePresentKHR(VkQueue queue,
                                                 const VkPresentInfoKHR *info) {
  REAL(vkQueuePresentKHR);
  if (!log_file) {
    log_file = fopen(getenv("PETAFAB_MOTION_FRAMES"), "w");
    if (!log_file)
      abort();
    int count = 0;
    SDL_Window **windows = SDL_GetWindows(&count);
    if (count != 1)
      abort();
    SDL_PropertiesID props = SDL_GetWindowProperties(windows[0]);
    display = SDL_GetPointerProperty(
        props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, NULL);
    surface = SDL_GetPointerProperty(
        props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, NULL);
    SDL_free(windows);
    if (!display || !surface)
      abort();
  }
  petafab_trace_present(display, surface, ++seq);
  fprintf(log_file, "%" PRIu64 " %" PRIu64 " %d %d %d %d %d\n", seq, now_ns(),
          x, y, held, wheels, offset);
  fflush(log_file);
  return impl(queue, info);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateSwapchainKHR(
    VkDevice device, const VkSwapchainCreateInfoKHR *description,
    const VkAllocationCallbacks *allocation, VkSwapchainKHR *swapchain) {
  REAL(vkCreateSwapchainKHR);
  VkResult result = impl(device, description, allocation, swapchain);
  fprintf(stderr, "Motion trace: vkCreateSwapchainKHR presentMode=%d result=%d\n",
          (int)description->presentMode, (int)result);
  return result;
}

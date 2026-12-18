#ifndef SHRINE_UIKIT_BRIDGE_H
#define SHRINE_UIKIT_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*shrine_keyboard_callback)(bool visible);

/* Marks the calling thread as the Shrine VM / Metal owner thread. */
void shrine_ios_set_vm_thread(void);
int shrine_ios_is_vm_thread(void);

/* Called from UIKit main thread once ShrineMetalView is created/resized. */
void shrine_uikit_bind_metal_layer(void* ca_metal_layer, float width_pt,
                                   float height_pt, float scale,
                                   float safe_top, float safe_right,
                                   float safe_bottom, float safe_left);
void shrine_uikit_update_metrics(float width_pt, float height_pt, float scale,
                                 float safe_top, float safe_right,
                                 float safe_bottom, float safe_left);
void shrine_uikit_set_keyboard_callback(shrine_keyboard_callback cb);

/* Thread-safe event injection from UIKit main thread -> VM thread. */
void shrine_uikit_push_pointer(uint64_t pointer_id, uint32_t kind,
                               uint32_t phase, uint32_t buttons,
                               uint32_t changed_button, uint32_t modifiers,
                               float x, float y);
void shrine_uikit_push_scroll(float x, float y, float dx, float dy,
                              uint32_t phase, uint32_t momentum,
                              uint32_t modifiers);
void shrine_uikit_push_gesture(uint64_t gesture_id, uint32_t kind,
                               uint32_t phase, uint32_t modifiers,
                               float cx, float cy, float tx, float ty,
                               float scale, float rotation);
void shrine_uikit_push_key(uint32_t hid_usage, uint32_t logical,
                           uint32_t phase, uint32_t modifiers);
void shrine_uikit_push_text_commit(const char* utf8, size_t len);
void shrine_uikit_push_surface_focus(bool focused);

#ifdef __cplusplus
}
#endif
#endif

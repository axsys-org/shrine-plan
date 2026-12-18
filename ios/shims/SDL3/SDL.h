#ifndef IOS_SHIM_SDL3_SDL_H
#define IOS_SHIM_SDL3_SDL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SDL_Window SDL_Window;
typedef uint32_t SDL_WindowID;
typedef uint64_t SDL_WindowFlags;
typedef uint32_t SDL_InitFlags;

#define SDL_INIT_VIDEO 0x00000020u

#define SDL_WINDOW_FULLSCREEN         0x0000000000000001ULL
#define SDL_WINDOW_HIDDEN             0x0000000000000008ULL
#define SDL_WINDOW_BORDERLESS         0x0000000000000010ULL
#define SDL_WINDOW_RESIZABLE          0x0000000000000020ULL
#define SDL_WINDOW_HIGH_PIXEL_DENSITY 0x0000000000002000ULL
#define SDL_WINDOW_ALWAYS_ON_TOP      0x0000000000010000ULL
#define SDL_WINDOW_METAL              0x0000000020000000ULL

typedef enum {
  SDL_EVENT_QUIT = 0x100,
  SDL_EVENT_WINDOW_CLOSE_REQUESTED = 0x206,
  SDL_EVENT_TEXT_EDITING = 0x302,
  SDL_EVENT_TEXT_INPUT = 0x303,
  SDL_EVENT_TEXT_EDITING_CANDIDATES = 0x306,
  SDL_EVENT_DROP_FILE = 0x1000,
  SDL_EVENT_DROP_TEXT = 0x1001,
  SDL_EVENT_DROP_BEGIN = 0x1002,
  SDL_EVENT_DROP_COMPLETE = 0x1003,
  SDL_EVENT_DROP_POSITION = 0x1004,
  SDL_EVENT_CLIPBOARD_UPDATE = 0x900,
} SDL_EventType;

typedef enum {
  SDL_ADDEVENT = 0,
  SDL_PEEKEVENT = 1,
  SDL_GETEVENT = 2,
} SDL_EventAction;

typedef struct {
  uint32_t type;
  uint32_t reserved;
  uint64_t timestamp;
  SDL_WindowID windowID;
} SDL_CommonEvent;

typedef struct {
  uint32_t type;
  uint32_t reserved;
  uint64_t timestamp;
  SDL_WindowID windowID;
  const char* text;
} SDL_TextInputEvent;

typedef struct {
  uint32_t type;
  uint32_t reserved;
  uint64_t timestamp;
  SDL_WindowID windowID;
  const char* text;
  int32_t start;
  int32_t length;
} SDL_TextEditingEvent;

typedef struct {
  uint32_t type;
  uint32_t reserved;
  uint64_t timestamp;
  SDL_WindowID windowID;
  float x;
  float y;
  const char* source;
  const char* data;
} SDL_DropEvent;

typedef struct {
  uint32_t type;
  uint32_t reserved;
  uint64_t timestamp;
  SDL_WindowID windowID;
  const char* const* candidates;
  int32_t num_candidates;
  int32_t selected_candidate;
  bool horizontal;
} SDL_TextEditingCandidatesEvent;

typedef struct {
  uint32_t type;
  uint32_t reserved;
  uint64_t timestamp;
  bool owner;
  int32_t num_mime_types;
  const char* const* mime_types;
} SDL_ClipboardEvent;

typedef union {
  uint32_t type;
  SDL_CommonEvent common;
  SDL_CommonEvent window;
  SDL_TextInputEvent text;
  SDL_TextEditingEvent edit;
  SDL_TextEditingCandidatesEvent edit_candidates;
  SDL_DropEvent drop;
  SDL_ClipboardEvent clipboard;
  uint8_t padding[128];
} SDL_Event;

bool SDL_IsMainThread(void);
SDL_InitFlags SDL_WasInit(SDL_InitFlags flags);
bool SDL_InitSubSystem(SDL_InitFlags flags);
const char* SDL_GetCurrentVideoDriver(void);
const char* SDL_GetError(void);
uint64_t SDL_GetTicksNS(void);
SDL_Window* SDL_CreateWindow(const char* title, int w, int h,
                             SDL_WindowFlags flags);
void SDL_DestroyWindow(SDL_Window* window);
SDL_WindowID SDL_GetWindowID(SDL_Window* window);
SDL_Window* SDL_GetWindowFromEvent(const SDL_Event* event);
bool SDL_PollEvent(SDL_Event* event);
int SDL_PeepEvents(SDL_Event* events, int numevents, SDL_EventAction action,
                   uint32_t minType, uint32_t maxType);

#ifdef __cplusplus
}
#endif
#endif

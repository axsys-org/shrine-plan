#ifndef IOS_SHIM_SDL3_SDL_METAL_H
#define IOS_SHIM_SDL3_SDL_METAL_H

#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void* SDL_MetalView;

SDL_MetalView SDL_Metal_CreateView(SDL_Window* window);
void SDL_Metal_DestroyView(SDL_MetalView view);
void* SDL_Metal_GetLayer(SDL_MetalView view);

#ifdef __cplusplus
}
#endif
#endif

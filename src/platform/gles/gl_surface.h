// SPDX-License-Identifier: CC0-1.0
// How Aurora hands its SDL window to the GLES backend: a chained struct of
// WGPUSurfaceDescriptor. SDL makes the OpenGL ES context for the window, so
// the backend needs the SDL2 window itself and no native handle.
#pragma once

#include <webgpu/webgpu.h>

struct SDL_Window;

#define MSCHARGED_STYPE_SURFACE_SOURCE_SDL2_WINDOW ((WGPUSType)0x7ffe0001)

typedef struct MschargedSurfaceSourceSDL2Window {
    WGPUChainedStruct chain;
    struct SDL_Window* window;
} MschargedSurfaceSourceSDL2Window;

#ifdef __cplusplus
extern "C" {
#endif
// Before the window is made: asks SDL for an OpenGL ES 3.1 context without
// depth, stencil or samples of its own.
void MschargedGlesPrepareWindow(void);
#ifdef __cplusplus
}
#endif

/* Minimal SDL shim for headless renders: only SDL_GetTicks is used by platform_sdl.c */
#pragma once
#include <stdint.h>
extern uint32_t g_sim_ms;
static inline uint32_t SDL_GetTicks(void) { return g_sim_ms; }

#pragma once
#include "../../external/sokol/c/sokol_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif
int engine_surface_width(void);
int engine_surface_height(void);
float engine_surface_dpi_scale(void);
sg_environment engine_surface_environment(void);
sg_swapchain engine_surface_swapchain(void);
sg_backend engine_shader_backend(void);
void engine_host_request_quit(int code);
void engine_host_toggle_fullscreen(void);
const char *engine_host_clipboard_string(void);
bool engine_is_headless(void);
#ifdef __cplusplus
}
#endif

// graphics_bindings.h - Graphics API JS 绑定
#ifndef GRAPHICS_BINDINGS_H
#define GRAPHICS_BINDINGS_H

#include "quickjs.h"
#include "sokol_gfx.h"
bool graphics_upload_queued_file_textures(void);
int graphics_register_render_texture(sg_image image, sg_view view);

// graphics.compose_layers hands a layer's four `fx` numbers and each of its pixels (straight
// RGB, 0..1, changed in place) to this function. The consumer registers it before any script
// composes; the engine gives the numbers no meaning beyond "the first is at least 0.5".
typedef void (*Graphics_Compose_Fx)(float rgb[3], const float fx[4]);
void graphics_set_compose_fx(Graphics_Compose_Fx fx);

// 初始化 graphics 模块
int js_init_graphics_module(JSContext *ctx);

#endif // GRAPHICS_BINDINGS_H

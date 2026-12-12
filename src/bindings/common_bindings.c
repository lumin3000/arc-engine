
#include "common_bindings.h"
#include "bedrock/engine_module.h"

// The module entry table. modules.mk passes -DARC_MODULE_<NAME> for every
// module in the consumer's ARC_MODULES, and only those modules get an entry
// here. A build that passes none of the defines predates the manifest and gets
// every module that has script bindings.
#if !defined(ARC_MODULE_CORE)
#define ARC_MODULE_CORE 1
#define ARC_MODULE_GFX 1
#define ARC_MODULE_SPRITE2D 1
#define ARC_MODULE_TEXT 1
#define ARC_MODULE_IMGUI 1
#define ARC_MODULE_INPUT 1
#define ARC_MODULE_AUDIO 1
#endif

#include "diag_bindings.h"
#include "engine_bindings.h"
#include "loader_buffer.h"

// coord / game / config APIs are required in every service context
// (consumer scripts call coord.screen_to_world from workers).
static void core_register(JSContext *ctx) {
  js_init_loader_module(ctx);
  js_init_diag_module(ctx);
  js_init_engine_module(ctx);
}
static const Arc_Module module_core = {.name = "core", .register_bindings = core_register};

#ifdef ARC_MODULE_GFX
#include "graphics_bindings.h"
#include "unified_mesh.h"
static void gfx_register(JSContext *ctx) {
  js_init_unified_mesh_module(ctx);
  js_init_graphics_module(ctx);
}
static const Arc_Module module_gfx = {
    .name = "gfx",
    .register_bindings = gfx_register,
    .before_frame = graphics_upload_queued_file_textures,
};
#endif

#ifdef ARC_MODULE_INPUT
#include "input_bindings.h"
static void input_register(JSContext *ctx) { js_init_input_module(ctx); }
static const Arc_Module module_input = {.name = "input", .register_bindings = input_register};
#endif

#ifdef ARC_MODULE_SPRITE2D
#include "batch.h"
#include "draw_bindings.h"
static void sprite2d_register(JSContext *ctx) {
  js_init_draw_module(ctx);
  js_init_batch_module(ctx);
}
static const Arc_Module module_sprite2d = {.name = "sprite2d", .register_bindings = sprite2d_register};
#endif

#ifdef ARC_MODULE_TEXT
#include "font_bindings.h"
static void text_register(JSContext *ctx) { js_init_font_module(ctx); }
static const Arc_Module module_text = {.name = "text", .register_bindings = text_register};
#endif

#ifdef ARC_MODULE_IMGUI
#include "imgui_bindings.h"
static void imgui_register(JSContext *ctx) { js_init_imgui_module(ctx); }
static const Arc_Module module_imgui = {.name = "imgui", .register_bindings = imgui_register};
#endif

#ifdef ARC_MODULE_AUDIO
#include "audio_bindings.h"
static void audio_register(JSContext *ctx) { js_init_audio_module(ctx); }
static const Arc_Module module_audio = {.name = "audio", .register_bindings = audio_register};
#endif

#ifdef ARC_MODULE_SCENE3D
#include "bedrock/scene3d/scene3d.h"
#include "scene3d_bindings.h"
static void scene3d_register(JSContext *ctx) { js_init_scene3d_module(ctx); }
static const Arc_Module module_scene3d = {
    .name = "scene3d",
    .init = scene3d_init,
    .shutdown = scene3d_shutdown,
    .register_bindings = scene3d_register,
};
#endif

#ifdef ARC_MODULE_PHYSICS
#include "bedrock/physics/physics.h"
#include "physics_bindings.h"
static void physics_register(JSContext *ctx) { js_init_physics_module(ctx); }
static const Arc_Module module_physics = {
    .name = "physics",
    .init = physics_init,
    .shutdown = physics_shutdown,
    .register_bindings = physics_register,
};
#endif

#ifdef ARC_MODULE_NET
#include "bedrock/net/net.h"
#include "net_bindings.h"
static void net_register(JSContext *ctx) { js_init_net_module(ctx); }
static const Arc_Module module_net = {
    .name = "net",
    .init = net_init,
    .shutdown = net_shutdown,
    .register_bindings = net_register,
};
#endif

static const Arc_Module *const selected_modules[] = {
    &module_core,
#ifdef ARC_MODULE_GFX
    &module_gfx,
#endif
#ifdef ARC_MODULE_INPUT
    &module_input,
#endif
#ifdef ARC_MODULE_SPRITE2D
    &module_sprite2d,
#endif
#ifdef ARC_MODULE_TEXT
    &module_text,
#endif
#ifdef ARC_MODULE_IMGUI
    &module_imgui,
#endif
#ifdef ARC_MODULE_AUDIO
    &module_audio,
#endif
#ifdef ARC_MODULE_SCENE3D
    &module_scene3d,
#endif
#ifdef ARC_MODULE_PHYSICS
    &module_physics,
#endif
#ifdef ARC_MODULE_NET
    &module_net,
#endif
    NULL,
};

const Arc_Module *const *arc_selected_modules(void) { return selected_modules; }

void arc_register_main_js_bindings(JSContext *ctx) {
  // The first call is for the bootstrap context on the main thread, before any
  // service thread exists; it hands the table to a kernel that was not given
  // one in Engine_Config.modules, so the per-frame module hooks run.
  for (const Arc_Module *const *m = arc_engine_use_modules(selected_modules); *m; m++)
    if ((*m)->register_bindings) (*m)->register_bindings(ctx);
}

void arc_register_render_js_bindings(JSContext *ctx) {
  // The render service receives the same bundle as the game service, so it
  // needs the same bindings; registering twice is harmless.
  arc_register_main_js_bindings(ctx);
}

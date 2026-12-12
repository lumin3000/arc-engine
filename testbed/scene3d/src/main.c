#include "bedrock/engine_main.h"
#include "bedrock/scene3d/scene3d.h"
#include "bedrock/screenshot.h"
#include "bedrock/utils/utils.h"
#include "bindings/common_bindings.h"

// The scene3d module on its own. The script builds the boxes; this file wires the module's two
// frame hooks and gives the script a screenshot call and a wall clock for the stress figures.

static JSValue js_host_screenshot(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  const char *path = argc >= 1 ? JS_ToCString(ctx, argv[0]) : NULL;
  if (!path) return JS_ThrowTypeError(ctx, "testHost.screenshot: path required");
  int rejected = screenshot_request(path);
  JS_FreeCString(ctx, path);
  if (rejected) return JS_ThrowInternalError(ctx, "testHost.screenshot: path rejected");
  return JS_UNDEFINED;
}

static JSValue js_host_wall_ms(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val; (void)argc; (void)argv;
  return JS_NewFloat64(ctx, seconds_since_init() * 1000.0);
}

static void register_bindings(JSContext *ctx) {
  JSValue global = JS_GetGlobalObject(ctx);
  JSValue host = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, host, "screenshot", JS_NewCFunction(ctx, js_host_screenshot, "screenshot", 1));
  JS_SetPropertyStr(ctx, host, "wall_ms", JS_NewCFunction(ctx, js_host_wall_ms, "wall_ms", 0));
  JS_SetPropertyStr(ctx, global, "testHost", host);
  JS_FreeValue(ctx, global);
}

int main(int argc, char *argv[]) {
  Engine_Config cfg = {
      .window_title = "scene3d",
      .window_w = 640,
      .window_h = 360,
      .default_run_mode = "shot",
      .consumer_camera = true,
      .modules = arc_selected_modules(),
      .on_pre_pass_render = scene3d_prepare,
      .on_post_mesh_render = scene3d_draw,
      .on_register_js_bindings = register_bindings,
  };
  Arc_Engine *eng = arc_engine_create(&cfg, argc, argv);
  if (!eng) return 1;
  return arc_engine_run(eng);
}

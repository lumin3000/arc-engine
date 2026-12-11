#include "bedrock/engine_main.h"
#include "bindings/diag_bindings.h"
#include "bindings/engine_bindings.h"
#include "bindings/loader_buffer.h"
#include <stdlib.h>

static void boot_register_js_bindings(JSContext *js_ctx) {
  js_init_loader_module(js_ctx);
  js_init_diag_module(js_ctx);
  js_init_engine_module(js_ctx);
}

int main(int argc, char *argv[]) {
  Engine_Config cfg = {
      .window_title = "boot-headless",
      .window_w = 640,
      .window_h = 360,
      .default_run_mode = "boot",
      .disable_default_camera_controls = true,
      .register_main_js_bindings = boot_register_js_bindings,
      .register_render_js_bindings = boot_register_js_bindings,
  };
  // The test picks these two Engine_Config values through the environment.
  cfg.disable_stdin_eval = getenv("BOOT_DISABLE_STDIN_EVAL") != NULL;
  const char *volume = getenv("BOOT_MASTER_VOLUME");
  if (volume) cfg.master_volume = strtof(volume, NULL);
  Arc_Engine *eng = arc_engine_create(&cfg, argc, argv);
  if (!eng) return 1;
  return arc_engine_run(eng);
}

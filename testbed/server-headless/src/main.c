#include "bedrock/engine_main.h"
#include "bindings/common_bindings.h"
#include "sokol_gfx.h"

#include <stdio.h>
#include <stdlib.h>

// A server host: no renderer, no audio, simulation in fixed steps.
// sokol_gfx is linked (the host layer still is) but must never be set up: checked every frame.
static void check_renderer(float delta_t) {
  (void)delta_t;
  static int reported = 0;
  if (sg_isvalid()) {
    fprintf(stderr, "[server-headless] renderer_initialised=1\n");
    exit(1);
  }
  if (!reported) fprintf(stderr, "[server-headless] renderer_initialised=0\n");
  reported = 1;
}

int main(int argc, char *argv[]) {
  Engine_Config cfg = {
      .window_title = "server-headless",
      .default_run_mode = "server",
      .disable_default_camera_controls = true,
      .server_mode = true,
      .sim_step_seconds = 1.0 / 60.0,
      .modules = arc_selected_modules(),
      .on_frame = check_renderer,
  };
  Arc_Engine *eng = arc_engine_create(&cfg, argc, argv);
  if (!eng) return 1;
  return arc_engine_run(eng);
}

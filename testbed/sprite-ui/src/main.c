#include "bedrock/engine_main.h"
#include "bindings/common_bindings.h"

// The 2D pipeline on its own: the script draws sprite-batch rectangles, a line of SDF text and
// one ImGui window. Everything comes from the module table; this file names no binding.
int main(int argc, char *argv[]) {
  Engine_Config cfg = {
      .window_title = "sprite-ui",
      .window_w = 640,
      .window_h = 360,
      .default_run_mode = "shot",
      .disable_default_camera_controls = true,
      .modules = arc_selected_modules(),
  };
  Arc_Engine *eng = arc_engine_create(&cfg, argc, argv);
  if (!eng) return 1;
  return arc_engine_run(eng);
}

#include "bedrock/engine_main.h"
#include "bindings/common_bindings.h"

// The physics module without a window: the script builds the boxes and steps the world.
int main(int argc, char *argv[]) {
  Engine_Config cfg = {
      .window_title = "physics-stack",
      .window_w = 640,
      .window_h = 360,
      .default_run_mode = "stack",
      .disable_default_camera_controls = true,
      .modules = arc_selected_modules(),
  };
  Arc_Engine *eng = arc_engine_create(&cfg, argc, argv);
  if (!eng) return 1;
  return arc_engine_run(eng);
}

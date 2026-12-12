#include "bedrock/engine_main.h"
#include "bindings/common_bindings.h"

// The net module without a window: one script listens and connects to itself over loopback.
int main(int argc, char *argv[]) {
  Engine_Config cfg = {
      .window_title = "net-loopback",
      .default_run_mode = "loopback",
      .disable_default_camera_controls = true,
      .server_mode = true,
      .modules = arc_selected_modules(),
  };
  Arc_Engine *eng = arc_engine_create(&cfg, argc, argv);
  if (!eng) return 1;
  return arc_engine_run(eng);
}

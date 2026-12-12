#ifndef ARC_SCENE3D_BINDINGS_H
#define ARC_SCENE3D_BINDINGS_H

#include "quickjs.h"

// globalThis.scene3d: set_camera, set_sun, set_shadow_range, set_boxes, stats, BOX_FLOATS, MAX_BOXES.
int js_init_scene3d_module(JSContext *ctx);

#endif

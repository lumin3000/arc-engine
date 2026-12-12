#ifndef ARC_PHYSICS_BINDINGS_H
#define ARC_PHYSICS_BINDINGS_H

#include "quickjs.h"

// globalThis.physics: the script side of bedrock/physics/physics.h.
int js_init_physics_module(JSContext *ctx);

#endif

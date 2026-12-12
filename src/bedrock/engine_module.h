#ifndef ARC_ENGINE_MODULE_H
#define ARC_ENGINE_MODULE_H

#include "quickjs.h"
#include <stdbool.h>

// One entry per selected engine module (see modules.mk). The kernel walks the
// table the consumer hands over in Engine_Config.modules and never names a
// module. Every function pointer is optional.
typedef struct Arc_Module {
    const char *name;

    // Once, on the main thread, right before the script runtime starts.
    void (*init)(void);

    // Once, after the script runtime has stopped; modules are shut down in
    // reverse table order.
    void (*shutdown)(void);

    // Installs the module's script globals into one JSContext. Called for the
    // bootstrap context and for every service context, so it must be safe to
    // call on any context and from any service thread.
    void (*register_bindings)(JSContext *js_ctx);

    // On the render thread at the start of every rendered frame, before the
    // frame's passes begin. Returning false fails the frame.
    bool (*before_frame)(void);
} Arc_Module;

// The table is NULL-terminated and must outlive the engine.
// Installs it when none is installed yet; returns the installed table.
const Arc_Module *const *arc_engine_use_modules(const Arc_Module *const *table);
const Arc_Module *const *arc_engine_modules(void);

// Runs register_bindings of every module in the installed table.
void arc_engine_register_module_bindings(JSContext *js_ctx);

// Engine_Config.service_bindings: true when the service with this name is
// listed there. Its bindings are then exactly those of the modules that
// arc_engine_register_service_bindings installs.
bool arc_engine_service_is_restricted(const char *service);
void arc_engine_register_service_bindings(JSContext *js_ctx, const char *service);

#endif

#ifndef ARC_ENGINE_STATE_H
#define ARC_ENGINE_STATE_H

#include "../types.h"
#include "quickjs.h"
#include <stdbool.h>
#include <stdint.h>

// Engine-internal state shared between engine_main.c (owner) and the
// engine bindings layer (reader). This header replaces the prior
// mechanism where engine_bindings.c redeclared Game_State / Core_Context
// as local typedefs and pulled window_w / window_h / ctx / argv via bare
// `extern` — see docs/s16_review.md §A4, §A5.

typedef struct {
    uint64_t ticks;
    double   game_time_elapsed;
    Vec3     cam_pos;
    Vec3     cam_rot;
    Vec3     cam_vel;
    float    zoom_level;
    float    desired_zoom_level;
    // Runtime zoom clamp range (defaults MIN_ZOOM_LEVEL/MAX_ZOOM_LEVEL).
    // Consumers narrow it via coord.set_camera_zoom_range; all zoom
    // clamps in engine_main.c read these instead of the compile-time
    // constants so tests can keep the wide range.
    float    zoom_min;
    float    zoom_max;
    // Mouse-anchored zoom: when set and the
    // zoom value actually changed this frame, cam_pos shifts so the world
    // point under the cursor stays fixed. Default off.
    int      zoom_to_cursor;
    // Stepped zoom: when > 0, zoom input moves zoom_level straight to the nearest level at
    // which one world unit spans a whole multiple of this many framebuffer pixels, with no
    // easing in between. A zoom set by script stays as given until the next zoom input.
    float    zoom_pixel_step;
} Game_State;

typedef struct {
    Game_State *gs;
    float       delta_t;
} Core_Context;

typedef void (*JS_Runtime_Game_Bindings_Fn)(JSContext *js_ctx);

// Registrar that installs engine-provided JS bindings into a JSContext.
// See common_bindings.h in the engine binding layer for ready-made implementations.
typedef void (*Engine_JS_Bindings_Registrar)(JSContext *js_ctx);

// Arc_Engine_State collects the scattered engine-lifetime globals into a
// single singleton so their lifecycle and ownership is no longer spread
// across file-scope statics in engine_main.c / js_runtime.c. See
// docs/s16_review.md §A2, §A3.
typedef struct {
    // Saved process-level argv (for app_restart etc.)
    char **saved_argv;
    int    saved_argc;

    // Last-frame timestamp used by engine_on_frame to compute delta_t.
    double last_frame_time;

    // JS runtime configuration overrides. Owned strings — freed when
    // replaced by js_runtime_set_* functions. engine_main.c forwards
    // Engine_Config fields into these slots before js_runtime_init().
    char *js_bootstrap_path;        // NULL => default
    char *js_main_script_path;      // NULL => default
    uint64_t js_exec_timeout_us;    // 0 when configured => disabled; default 5,000,000 us
    bool js_exec_timeout_configured;
    bool stdin_eval_disabled;       // Engine_Config.disable_stdin_eval
    JS_Runtime_Game_Bindings_Fn js_game_bindings_fn;

    // Engine-binding registrar invoked inside js_init_message_module
    // (which jtask weak-links and calls for every worker ctx + the
    // bootstrap ctx). Consumers supply arc_register_main_js_bindings
    // from common_bindings.h via Engine_Config.
    Engine_JS_Bindings_Registrar js_main_bindings_registrar;

    // Engine-binding registrar for the render_service worker ctx,
    // invoked from do_inject_render_modules. Currently identical to the
    // main registrar (shared bundle); separate slot for future
    // divergence.
    Engine_JS_Bindings_Registrar js_render_bindings_registrar;

    // Per-frame hook invoked inside the render pass, after mesh queue
    // 0..4000 has been submitted, before the main quad draw loop. Games
    // with custom render paths (skinned animation etc.) install a hook
    // here via Engine_Config.on_post_mesh_render. NULL = no-op.
    void (*post_mesh_render_hook)(void);

    // Per-frame hook invoked before the swapchain pass begins, for
    // offscreen passes. Set via Engine_Config.on_pre_pass_render.
    void (*pre_pass_render_hook)(void);

    // Per-frame hook inside the swapchain pass, after the main sprite batch and
    // before the 4000+ overlay band. Set via Engine_Config.on_post_main_render.
    void (*post_main_render_hook)(void);
    // Per-frame hook inside the swapchain pass right after it begins, before the
    // sprite batches and mesh queues. Set via Engine_Config.on_pass_begin_render.
    void (*pass_begin_render_hook)(void);
    // render queue at which the 0-4000 band is split around post_mesh_render_hook (0 = after the band)
    int post_mesh_render_queue;

    // NULL-terminated module entry table (engine_module.h), or NULL. Set once
    // through arc_engine_use_modules before any service thread exists.
    const struct Arc_Module *const *modules;
} Arc_Engine_State;

// Returns the singleton. Never NULL. Storage is in engine_main.c.
Arc_Engine_State *arc_engine_state(void);

// Owned by engine_main.c. Do not mutate from bindings except through the
// established setter paths (camera_set_position etc.).
extern Core_Context ctx;
extern int   window_w;
extern int   window_h;
extern float g_master_volume;

// Seconds on the clock that drives time-dependent drawing: the frame clock
// when Engine_Config.fixed_frame_seconds is in effect, the wall clock otherwise.
double engine_draw_time(void);

// Engine_Config.server_mode, sim_step_seconds, frame_service and command_service as in effect.
bool engine_server_mode(void);
double engine_sim_step_seconds(void);
const char *engine_frame_service_name(void);
const char *engine_command_service_name(void);
// Simulation steps that became due since the last call (see Engine_Config.sim_step_seconds).
unsigned engine_take_sim_steps(void);

// True when the fixed frame clock is in effect; *seconds then receives the
// frame clock's current time.
bool engine_fixed_frame_time(double *seconds);

// Engine_Config.fixed_frame_seconds as in effect (after the environment override); 0 on the wall clock.
double engine_fixed_frame_seconds(void);

char **app_get_argv(void);
int    app_get_argc(void);

#endif

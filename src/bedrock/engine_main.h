#ifndef ARC_ENGINE_MAIN_H
#define ARC_ENGINE_MAIN_H

#include "../types.h"
#include "../../external/sokol/c/sokol_app.h"
#include "quickjs.h"
#include <stdbool.h>

struct Arc_Module;

// Engine entry point. Called by the game's main(). The engine owns the
// sapp_run loop, init/frame/cleanup/event callbacks, argument parsing,
// camera controls, stdin command handling, audio updates, and
// js_runtime rendering. The game customizes behavior via Engine_Config.

// Script bindings of one named service; see Engine_Config.service_bindings.
typedef struct {
    const char *service;             // the name the service is created with
    const char *const *modules;      // NULL-terminated module names; NULL = no engine bindings at all
} Engine_Service_Bindings;

typedef struct {
    // Window
    const char *window_title;        // required
    int window_w;                    // defaults to 1280 if 0
    int window_h;                    // defaults to 720  if 0
    bool high_dpi;                   // full-resolution framebuffer; screen/input units stay logical

    // Optional: process singleton lock. Set to enable a /tmp/<app_name>.lock
    // flock-based check at arc_engine_create(). A second process with the
    // same app_name finds the lock held, prints diagnostic info from the
    // lock file (pid/started/cwd/argv) to stderr, and arc_engine_create
    // returns NULL so the caller can exit non-zero. NULL = no lock (legacy).
    const char *app_name;

    // Startup
    const char *default_run_mode;    // default value for --mode (game-defined)
    float master_volume;             // 0 = engine default (0.25); > 0 = that volume, at most 1; < 0 = silent
    float zoom_level;                // initial zoom; 2.0 if 0
    Vec3 camera_initial_pos;
    Vec3 camera_initial_rot;

    // Base orthographic half-height at zoom_level=1.0. 0 falls back to
    // the engine default of 10.0f — matching previous hardcoded behaviour.
    float base_ortho_size;

    // Pixel-art consumers: sample the sprite atlas with nearest-neighbour instead of the
    // default linear filter, so scaled-up sprites stay sharp blocks instead of blurring.
    // Default (false) keeps linear filtering.
    bool nearest_sampling;

    // If true, the consumer owns the main camera: the kernel neither applies
    // the built-in camera controls nor rewrites the main camera's ortho size,
    // aspect, position and rotation from its own state every frame. A consumer
    // that draws with its own view and projection matrices sets this.
    // Default (false) keeps the kernel-driven orthographic camera.
    bool consumer_camera;

    // If true, the engine does NOT apply the built-in WASD pan, Q/E zoom,
    // and mouse-scroll zoom each frame. Default (false) keeps legacy
    // behaviour; UI-only or JS-driven games set this to true.
    bool disable_default_camera_controls;

    // WASD pan speed (world units / sec). 0 falls back to engine default
    // 3.0f. With World Units (1 unit = 1 cell) this is too slow for
    // games with large cell maps; such games bump this to e.g. 60.
    // Pixel-style games leave at default.
    float camera_pan_speed;

    // Frame-rate cap in fps, enforced at the JS frame-issue gate:
    // js_runtime_render issues a render-service "frame" request at most
    // once per 1/cap seconds (engine_frame_rate_allow); engine frame
    // callbacks themselves are never throttled. 0 = no cap, which is the
    // default and preserves pre-change behaviour. The ARC_FRAME_CAP env
    // var overrides this at startup (invalid values are fatal); see
    // engine_main.c.
    int frame_cap_fps;

    // Fixed frame clock in seconds per frame, for reproducible runs. 0 (the
    // default) reads the wall clock. With a value > 0, frame N (counted from 1)
    // sees delta_t equal to this value and an elapsed time of N times this
    // value, however long the frame really took; shader time follows the same
    // clock. The ARC_FIXED_FRAME_SECONDS env var overrides this at startup
    // (invalid values are fatal).
    double fixed_frame_seconds;

    // Fixed simulation step in seconds. 0 (the default): no simulation steps,
    // scripts do everything in their frame callbacks as before. With a value
    // > 0 every frame request carries the number of whole steps that have
    // become due, and the frame service runs SimStepCallbacks that many times
    // before the frame's own callbacks. Simulation written against these steps
    // runs at the same rate whatever the frame rate is. On the wall clock the
    // count follows real time (at most 5 a frame, the rest is dropped); on the
    // fixed frame clock it is exactly 1 for every frame request.
    double sim_step_seconds;

    // Server host: no renderer and no audio device. Nothing of sokol_gfx or
    // the sound layer is initialised, on_render_ready is not called and a
    // frame's GPU section is skipped; frames still run as host beats, so
    // startup steps, frame callbacks and simulation steps work. Needs the
    // headless host, and a module selection without script bindings that
    // touch the GPU. Default false.
    bool server_mode;

    // Names under which the service that receives frame requests and the one
    // that receives standard-input commands register themselves
    // (message.register_service). NULL = "render" and "game".
    const char *frame_service;
    const char *command_service;

    // Per-resume JavaScript execution timeout budget in milliseconds, enforced
    // on both the bootstrap runtime and every jtask service runtime.
    // 0 = engine default (5000 ms); < 0 = disable execution timeout.
    int js_exec_timeout_ms;

    // true: an {"cmd":"eval"} line on standard input is refused before any
    // script sees it. false (the default) keeps the development behaviour:
    // the render service evaluates its "js" text.
    bool disable_stdin_eval;

    // Optional: override paths for jtask bootstrap and the main JS entry.
    // Useful for consumers that bundle the engine as a submodule, where
    // the default "external/jtask/..." is not where jtask actually lives.
    // Typical values for a consumer with the engine as a submodule at
    // ./external/<engine>/ :
    //   .jtask_bootstrap_path  = "external/<engine>/external/jtask/jslib/bootstrap.js"
    //   .js_main_script_path   = "scripts/main.js"  // or leave NULL; game keeps its own
    const char *jtask_bootstrap_path;
    const char *js_main_script_path;

    // Game callbacks ------------------------------------------------------
    // All optional. Called by the engine at the right points in the frame
    // lifecycle. The game uses these to register its own sprites, JS
    // bindings, and per-frame logic.

    // Invoked after engine subsystems are initialized but before
    // js_runtime_init(). Game should call engine_register_sprites() here.
    void (*on_init)(void);

    // Invoked after render_init() — sokol context is live and the engine
    // has populated default VIEW_* slots with 1x1 dummies. This is the
    // correct place for the game to load textures and call
    // engine_register_view() to override dummy slots (game-defined
    // fragment shader textures).
    void (*on_render_ready)(void);

    // Invoked every frame inside the render pass, after the sprite batches
    // and after the meshes and instanced meshes of the render queues below
    // 4000, before the queues from 4000 up (overlays). With
    // engine_set_post_mesh_render_queue(rq) it runs earlier: between the
    // queues below rq and those from rq up to 4000. Consumers with their
    // own render paths (skinned animation, particles) install a hook here.
    // NULL = no-op.
    void (*on_post_mesh_render)(void);

    // Invoked every frame before the swapchain render pass begins (outside
    // any pass). Modules that render into offscreen targets (sg_begin_pass
    // with attachments) and composite them later from on_post_mesh_render
    // install a hook here. NULL = no-op.
    void (*on_pre_pass_render)(void);

    // Invoked every frame inside the swapchain pass after the main sprite batch,
    // before the overlay band (render queue 4000+). NULL = no-op.
    void (*on_post_main_render)(void);

    // Invoked every frame inside the swapchain pass right after it begins, before
    // the sprite batches and every mesh queue: what the hook draws is the
    // backdrop of the frame. NULL = no-op.
    void (*on_pass_begin_render)(void);

    // Module entry table for the modules this consumer selected in its
    // ARC_MODULES (modules.mk); pass arc_selected_modules() from
    // common_bindings.h. With a table and no registrar below, the kernel
    // installs the bindings of exactly these modules into every JSContext.
    // NULL keeps the registrar-only behaviour.
    const struct Arc_Module *const *modules;

    // Services that must not see the full binding set, for running script
    // the consumer does not trust. A service created with a listed name gets
    // the bindings of the listed modules only: no other module, none of the
    // consumer's bindings (on_register_js_bindings), and no `message` object.
    // What jtask itself gives every service stays. Terminated by an entry
    // with service == NULL; NULL = every service gets everything (default).
    // Needs .modules.
    const Engine_Service_Bindings *service_bindings;

    // Installs engine-provided JS bindings into each JSContext. jtask
    // weak-links js_init_message_module and calls it for every worker
    // ctx plus the bootstrap ctx, and the engine invokes this registrar
    // inside js_init_message_module. Consumers typically pass
    // arc_register_main_js_bindings from common_bindings.h.
    // Required unless .modules is set — with neither, js_init_message_module
    // logs an error and the worker will see no engine globals.
    void (*register_main_js_bindings)(JSContext *js_ctx);

    // Installs engine-provided JS bindings into the render_service
    // worker ctx after service creation (do_inject_render_modules).
    // Consumers typically pass arc_register_render_js_bindings from
    // common_bindings.h. Required for render_service to render unless
    // .modules is set.
    void (*register_render_js_bindings)(JSContext *js_ctx);

    // Invoked INSIDE js_runtime_init() — after engine JS bindings are
    // registered, before scripts/main.js is evaluated (and before any
    // jtask service worker sees the global scope). This is the correct
    // place to register game-specific JS bindings; registering later
    // causes service workers to race with the registration and see
    // undefined globals.
    void (*on_register_js_bindings)(JSContext *js_ctx);

    // Invoked every frame before the engine renders. Game-side update.
    void (*on_frame)(float delta_t);

    // Invoked on shutdown, before sg_shutdown().
    void (*on_cleanup)(void);
} Engine_Config;

// Object-style engine handle. The engine is a process-level singleton
// backed by sapp_run; arc_engine_create()/run() is the public entry
// pattern preferred over the older `engine_run(cfg, argc, argv)` that
// coupled configuration and execution in a single call.
//
// Typical usage:
//
//   Arc_Engine *eng = arc_engine_create(&cfg, argc, argv);
//   return arc_engine_run(eng);   // does not return
//
// arc_engine_create() only records configuration; subsystem initialization
// happens inside arc_engine_run() when sapp invokes the init callback.
// Between create and run the game may inspect the engine handle but
// should not expect the JS context to be available yet — call
// arc_engine_js_context() from within a callback that fires after
// js_runtime_init() (e.g. on_register_js_bindings).

typedef struct Arc_Engine Arc_Engine;

Arc_Engine *arc_engine_create(const Engine_Config *cfg, int argc, char **argv);
int         arc_engine_run(Arc_Engine *eng);           // does not return
JSContext  *arc_engine_js_context(Arc_Engine *eng);    // NULL before js_runtime_init

// Block built-in camera input while an application owns a modal view.
void engine_set_camera_controls_blocked(bool blocked);

// Block only the built-in scroll-wheel zoom (keyboard pan/zoom untouched) —
// for pointer-over-UI regions with their own wheel handling (scroll lists).
void engine_set_camera_wheel_blocked(bool blocked);

// Frame-rate cap: setting = Engine_Config.frame_cap_fps plus runtime
// updates via engine_set_frame_cap_fps; env_override = ARC_FRAME_CAP value
// (-1 when unset, which wins over setting when >= 0); effective is what the
// frame-issue gate (engine_frame_rate_allow) actually uses.
void engine_set_frame_cap_fps(int fps);
void engine_get_frame_cap(int *setting, int *effective, int *env_override);

// Frame-issue gate used by js_runtime_render: returns true (and stamps the
// issue time) when the effective cap allows another JS render frame. cap<=0
// always returns true. This is where the cap actually bites — the engine frame
// callback itself is never throttled.
bool engine_frame_rate_allow(void);

// Internal engine state (window_w / window_h / ctx / argv / g_master_volume)
// lives in engine_state.h. Not intended as game-facing API.

#endif

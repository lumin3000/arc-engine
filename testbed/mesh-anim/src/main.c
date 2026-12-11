#include "bedrock/engine_main.h"
#include "bedrock/engine_module.h"
#include "bedrock/engine_host.h"
#include "bedrock/gfx/camera.h"
#include "bedrock/ozz/ozzutil.h"
#include "bedrock/ozz/skinned_shader.h"
#include "bindings/diag_bindings.h"
#include "bindings/engine_bindings.h"
#include "bindings/graphics_bindings.h"
#include "bindings/loader_buffer.h"
#ifndef ARC_HEADLESS
#include "bedrock/screenshot.h"
#endif
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// One ozz skinned actor, driven from C: the engine ships the ozz wrapper and the skinned
// shader but no script binding for them. The script reads its state through
// skinnedActor.status().

#define ACTOR_DIR "external/ozz-animation/media/bin/"
#define ACTOR_PROBE_JOINT "LeftFoot"
#define ACTOR_SCALE 2.5f
#define ACTOR_X 7.0f
#define ACTOR_Z 0.0f
// Fixed step, so the pose at a given frame number is the same on every run.
#define ACTOR_SECONDS_PER_FRAME (1.0 / 60.0)

// Negative: the animation advances by the fixed step. Otherwise the pose stays at this time,
// so a screenshot shows the same pose whichever rendered frame it is taken from.
static _Atomic double g_actor_hold_seconds = -1.0;

static struct {
  ozz_instance_t *instance;
  sg_pipeline pipeline;
  sg_buffer instance_buffer;
  sg_view diffuse_view;
  sg_sampler diffuse_sampler;
  double seconds;
  int updates;
  int draws;
} g_actor;

static void actor_fatal(const char *what, const char *detail) {
  fprintf(stderr, "[FATAL] [mesh-anim] %s: %s\n", what, detail);
  exit(1);
}

static void *read_file(const char *path, size_t *out_size) {
  FILE *f = fopen(path, "rb");
  if (!f) actor_fatal("cannot open", path);
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (size <= 0) actor_fatal("empty file", path);
  void *data = malloc((size_t)size);
  if (!data || fread(data, 1, (size_t)size, f) != (size_t)size) actor_fatal("short read", path);
  fclose(f);
  *out_size = (size_t)size;
  return data;
}

// ozz checks at process exit that everything it allocated was returned, so this also runs
// from atexit: a fatal exit elsewhere must end with its own message and exit code.
static void actor_release(void) {
  if (!g_actor.instance) return;
  ozz_destroy_instance(g_actor.instance);
  g_actor.instance = NULL;
  ozz_shutdown();
}

static void actor_setup(void) {
  // A tilted view of a 3D scene: the eye orbits the origin and the nearer surface wins.
  camera_set_orbit(camera_get_main(), 40.0f);
  camera_set_depth_near_wins(camera_get_main(), true);

  ozz_setup(&(ozz_desc_t){.max_palette_joints = 64, .max_instances = 1});
  g_actor.instance = ozz_create_instance(0);
  atexit(actor_release);

  size_t size;
  void *data = read_file(ACTOR_DIR "pab_skeleton.ozz", &size);
  ozz_load_skeleton(g_actor.instance, data, size);
  free(data);
  data = read_file(ACTOR_DIR "pab_walk.ozz", &size);
  ozz_load_animation(g_actor.instance, data, size);
  free(data);
  data = read_file(ACTOR_DIR "arnaud_mesh_4.ozz", &size);
  ozz_load_mesh(g_actor.instance, data, size);
  free(data);
  if (!ozz_all_loaded(g_actor.instance)) actor_fatal("ozz data rejected", ACTOR_DIR);

  const uint8_t white[4] = {255, 255, 255, 255};
  sg_image diffuse = sg_make_image(&(sg_image_desc){
      .width = 1, .height = 1, .pixel_format = SG_PIXELFORMAT_RGBA8,
      .data.mip_levels[0] = {.ptr = white, .size = sizeof(white)},
  });
  g_actor.diffuse_view = sg_make_view(&(sg_view_desc){.texture.image = diffuse});
  g_actor.diffuse_sampler = sg_make_sampler(&(sg_sampler_desc){
      .min_filter = SG_FILTER_LINEAR, .mag_filter = SG_FILTER_LINEAR,
  });

  // One instance: rows of a transposed 4x3 model matrix, then the joint texture row.
  // Scaled up and placed beside the instanced block, so a screenshot shows it whole.
  const float instance[16] = {
      ACTOR_SCALE, 0, 0, ACTOR_X,
      0, ACTOR_SCALE, 0, 0,
      0, 0, ACTOR_SCALE, ACTOR_Z,
      0, 0, 0, 0,
  };
  g_actor.instance_buffer = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(instance)});

  sg_pipeline_desc desc = {0};
  desc.shader = sg_make_shader(skinned_shader_desc(engine_shader_backend()));
  desc.index_type = SG_INDEXTYPE_UINT16;
  desc.face_winding = SG_FACEWINDING_CCW;
  desc.cull_mode = SG_CULLMODE_BACK;
  desc.depth.write_enabled = true;
  desc.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  desc.layout.buffers[0].stride = sizeof(ozz_vertex_t);
  desc.layout.attrs[ATTR_skinned_position] =
      (sg_vertex_attr_state){.format = SG_VERTEXFORMAT_FLOAT3, .offset = offsetof(ozz_vertex_t, position)};
  desc.layout.attrs[ATTR_skinned_normal] =
      (sg_vertex_attr_state){.format = SG_VERTEXFORMAT_BYTE4N, .offset = offsetof(ozz_vertex_t, normal)};
  desc.layout.attrs[ATTR_skinned_jindices] =
      (sg_vertex_attr_state){.format = SG_VERTEXFORMAT_UBYTE4, .offset = offsetof(ozz_vertex_t, joint_indices)};
  desc.layout.attrs[ATTR_skinned_jweights] =
      (sg_vertex_attr_state){.format = SG_VERTEXFORMAT_UBYTE4N, .offset = offsetof(ozz_vertex_t, joint_weights)};
  desc.layout.attrs[ATTR_skinned_texcoord0] =
      (sg_vertex_attr_state){.format = SG_VERTEXFORMAT_FLOAT2, .offset = offsetof(ozz_vertex_t, uv)};
  desc.layout.buffers[1].stride = 16 * sizeof(float);
  desc.layout.buffers[1].step_func = SG_VERTEXSTEP_PER_INSTANCE;
  desc.layout.attrs[ATTR_skinned_inst_xxxx] =
      (sg_vertex_attr_state){.format = SG_VERTEXFORMAT_FLOAT4, .offset = 0, .buffer_index = 1};
  desc.layout.attrs[ATTR_skinned_inst_yyyy] =
      (sg_vertex_attr_state){.format = SG_VERTEXFORMAT_FLOAT4, .offset = 16, .buffer_index = 1};
  desc.layout.attrs[ATTR_skinned_inst_zzzz] =
      (sg_vertex_attr_state){.format = SG_VERTEXFORMAT_FLOAT4, .offset = 32, .buffer_index = 1};
  desc.layout.attrs[ATTR_skinned_inst_meta] =
      (sg_vertex_attr_state){.format = SG_VERTEXFORMAT_FLOAT4, .offset = 48, .buffer_index = 1};
  g_actor.pipeline = sg_make_pipeline(&desc);
  if (sg_query_pipeline_state(g_actor.pipeline) != SG_RESOURCESTATE_VALID) {
    actor_fatal("skinned pipeline", "creation failed");
  }
}

// Runs once per rendered frame: the joint texture accepts one upload per frame.
static void actor_update(void) {
  double hold = atomic_load(&g_actor_hold_seconds);
  if (hold >= 0.0) {
    g_actor.seconds = hold;
  } else {
    g_actor.seconds += ACTOR_SECONDS_PER_FRAME;
  }
  ozz_update_instance(g_actor.instance, g_actor.seconds);
  ozz_update_joint_texture();
  g_actor.updates++;
}

static void actor_draw(void) {
  vs_skinned_params_t params = {0};
  memcpy(&params.view_proj, &camera_get_main()->vp_matrix, sizeof(Matrix4));

  sg_apply_pipeline(g_actor.pipeline);
  sg_apply_uniforms(UB_vs_skinned_params, &SG_RANGE(params));
  sg_bindings bind = {0};
  bind.vertex_buffers[0] = ozz_vertex_buffer(g_actor.instance);
  bind.vertex_buffers[1] = g_actor.instance_buffer;
  bind.index_buffer = ozz_index_buffer(g_actor.instance);
  bind.views[VIEW_joint_tex] = ozz_joint_texture_view();
  bind.samplers[SMP_joint_smp] = ozz_joint_sampler();
  bind.views[VIEW_diffuse_tex] = g_actor.diffuse_view;
  bind.samplers[SMP_diffuse_smp] = g_actor.diffuse_sampler;
  sg_apply_bindings(&bind);
  sg_draw(0, ozz_num_triangle_indices(g_actor.instance), 1);
  g_actor.draws++;
}

static JSValue js_actor_status(JSContext *ctx, JSValueConst this_val, int argc,
                               JSValueConst *argv) {
  (void)this_val;
  (void)argc;
  (void)argv;
  float joint[3] = {0};
  if (!g_actor.instance ||
      !ozz_get_joint_model_pos(g_actor.instance, ACTOR_PROBE_JOINT, joint)) {
    return JS_ThrowInternalError(ctx, "skinnedActor.status: joint %s not available",
                                 ACTOR_PROBE_JOINT);
  }
  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "indices",
                    JS_NewInt32(ctx, ozz_num_triangle_indices(g_actor.instance)));
  JS_SetPropertyStr(ctx, obj, "updates", JS_NewInt32(ctx, g_actor.updates));
  JS_SetPropertyStr(ctx, obj, "draws", JS_NewInt32(ctx, g_actor.draws));
  JSValue pos = JS_NewArray(ctx);
  for (uint32_t i = 0; i < 3; i++) {
    JS_SetPropertyUint32(ctx, pos, i, JS_NewFloat64(ctx, joint[i]));
  }
  JS_SetPropertyStr(ctx, obj, "joint", pos);
  return obj;
}

static JSValue js_actor_hold(JSContext *ctx, JSValueConst this_val, int argc,
                             JSValueConst *argv) {
  (void)this_val;
  double seconds;
  if (argc < 1 || JS_ToFloat64(ctx, &seconds, argv[0])) {
    return JS_ThrowTypeError(ctx, "skinnedActor.hold: seconds required");
  }
  if (!(seconds >= 0.0)) {
    return JS_ThrowRangeError(ctx, "skinnedActor.hold: seconds must be >= 0");
  }
  atomic_store(&g_actor_hold_seconds, seconds);
  return JS_UNDEFINED;
}

// Saves the next rendered frame as a PNG. Only a host with a window has pixels.
static JSValue js_host_screenshot(JSContext *ctx, JSValueConst this_val, int argc,
                                  JSValueConst *argv) {
  (void)this_val;
#ifdef ARC_HEADLESS
  (void)argc;
  (void)argv;
  return JS_ThrowInternalError(ctx, "testHost.screenshot: headless host has no image");
#else
  const char *path = argc >= 1 ? JS_ToCString(ctx, argv[0]) : NULL;
  if (!path) return JS_ThrowTypeError(ctx, "testHost.screenshot: path required");
  int rejected = screenshot_request(path);
  JS_FreeCString(ctx, path);
  if (rejected) return JS_ThrowInternalError(ctx, "testHost.screenshot: path rejected");
  return JS_UNDEFINED;
#endif
}

static void mesh_anim_register_bindings(JSContext *js_ctx) {
  js_init_loader_module(js_ctx);
  js_init_diag_module(js_ctx);
  js_init_engine_module(js_ctx);
  js_init_graphics_module(js_ctx);

  JSValue global = JS_GetGlobalObject(js_ctx);
  JSValue actor = JS_NewObject(js_ctx);
  JS_SetPropertyStr(js_ctx, actor, "status",
                    JS_NewCFunction(js_ctx, js_actor_status, "status", 0));
  JS_SetPropertyStr(js_ctx, actor, "hold",
                    JS_NewCFunction(js_ctx, js_actor_hold, "hold", 1));
  JS_SetPropertyStr(js_ctx, global, "skinnedActor", actor);
  JSValue host = JS_NewObject(js_ctx);
  JS_SetPropertyStr(js_ctx, host, "screenshot",
                    JS_NewCFunction(js_ctx, js_host_screenshot, "screenshot", 1));
  JS_SetPropertyStr(js_ctx, global, "testHost", host);
  JS_FreeValue(js_ctx, global);
}

// This project registers its bindings by hand, so it also hands the kernel the
// gfx module's per-frame texture upload.
static const Arc_Module mesh_anim_gfx = {.name = "gfx", .before_frame = graphics_upload_queued_file_textures};
static const Arc_Module *const mesh_anim_modules[] = {&mesh_anim_gfx, NULL};

int main(int argc, char *argv[]) {
  Engine_Config cfg = {
      .window_title = "mesh-anim",
      .window_w = 640,
      .window_h = 360,
      .default_run_mode = "scene",
      .camera_initial_rot = {35.0f, 45.0f, 0.0f},
      .base_ortho_size = 16.0f,
      .disable_default_camera_controls = true,
      .on_render_ready = actor_setup,
      .on_pre_pass_render = actor_update,
      .on_post_mesh_render = actor_draw,
      .on_cleanup = actor_release,
      .modules = mesh_anim_modules,
      .register_main_js_bindings = mesh_anim_register_bindings,
      .register_render_js_bindings = mesh_anim_register_bindings,
  };
  Arc_Engine *eng = arc_engine_create(&cfg, argc, argv);
  if (!eng) return 1;
  return arc_engine_run(eng);
}

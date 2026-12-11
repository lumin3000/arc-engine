#include "bedrock/engine_main.h"
#include "bedrock/engine_host.h"
#include "bedrock/screenshot.h"
#include "bedrock/splat/artmesh.h"
#include "bedrock/splat/artsurface.h"
#include "bedrock/splat/splat.h"
#include "bindings/diag_bindings.h"
#include "bindings/engine_bindings.h"
#include "bindings/loader_buffer.h"
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The splat module with the engine's own splat_user.glsl and geometry made here: a sphere and
// a cube of splats, an art mesh box and an art surface ground, lit by the sun and one local light.

#define ART_W 320
#define ART_H 180
#define ART_WORLD 0.05f   // world units an art pixel
#define DAB_SPACING 0.06f
#define SCENE_RADIUS 8.0f

// Palette: 0 is the background, then three tones (dark, base, light) of four hues.
enum { HUE_GROUND, HUE_SPHERE, HUE_CUBE, HUE_BOX, HUE_N };
static const uint8_t g_tones[HUE_N][3][3] = {
    {{92, 104, 82}, {136, 150, 112}, {178, 190, 148}},
    {{132, 56, 48}, {198, 92, 70}, {240, 150, 112}},
    {{44, 78, 128}, {72, 124, 186}, {128, 176, 226}},
    {{120, 96, 44}, {186, 152, 70}, {236, 208, 124}},
};
// A splat row carries its colour with red in the low byte; a palette entry is 0xRRGGBB.
static uint32_t dab_rgb(const uint8_t rgb[3]) {
  return (uint32_t)rgb[0] | (uint32_t)rgb[1] << 8 | (uint32_t)rgb[2] << 16;
}
static uint32_t palette_rgb(const uint8_t rgb[3]) {
  return (uint32_t)rgb[0] << 16 | (uint32_t)rgb[1] << 8 | (uint32_t)rgb[2];
}

static _Atomic float g_sun_phase = 0.4f;
static Splat_View g_view;

static void scene_fatal(const char *what) {
  fprintf(stderr, "[FATAL] [splat-neutral] %s\n", what);
  exit(1);
}

typedef struct {
  float *rows;
  uint32_t count, capacity;
} Dabs;

// One flat solid dab at p facing n: Sigma = st^2 I + (sn^2 - st^2) n n^T.
static void push_dab(Dabs *d, const float p[3], const float n[3], uint32_t rgb) {
  if (d->count == d->capacity) {
    d->capacity = d->capacity ? d->capacity * 2 : 4096;
    d->rows = realloc(d->rows, (size_t)d->capacity * SPLAT_FLOATS * sizeof(float));
    if (!d->rows) scene_fatal("out of memory");
  }
  const float st = DAB_SPACING, sn = 0.5f * st, dd = sn * sn - st * st;
  float *o = d->rows + (size_t)d->count++ * SPLAT_FLOATS;
  memset(o, 0, SPLAT_FLOATS * sizeof(float));
  o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; o[3] = 4.0f;
  o[4] = st * st + dd * n[0] * n[0]; o[5] = dd * n[0] * n[1]; o[6] = dd * n[0] * n[2]; o[7] = (float)rgb;
  o[8] = st * st + dd * n[1] * n[1]; o[9] = dd * n[1] * n[2]; o[10] = st * st + dd * n[2] * n[2];
}

static void add_sphere(Dabs *d, const float centre[3], float radius, uint32_t rgb) {
  const int n = (int)(4.0f * 3.14159265f * radius * radius / (DAB_SPACING * DAB_SPACING));
  for (int i = 0; i < n; i++) {
    // Fibonacci lattice: even coverage without a pole.
    const float y = 1.0f - 2.0f * ((float)i + 0.5f) / (float)n, r = sqrtf(1.0f - y * y);
    const float a = 2.39996323f * (float)i;
    const float dir[3] = {r * cosf(a), y, r * sinf(a)};
    const float p[3] = {centre[0] + radius * dir[0], centre[1] + radius * dir[1], centre[2] + radius * dir[2]};
    push_dab(d, p, dir, rgb);
  }
}

static void add_cube(Dabs *d, const float centre[3], float half, uint32_t rgb) {
  const int n = (int)(2.0f * half / DAB_SPACING);
  for (int face = 0; face < 6; face++) {
    const int axis = face / 2;
    const float sign = face & 1 ? 1.0f : -1.0f;
    float normal[3] = {0, 0, 0};
    normal[axis] = sign;
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) {
      float p[3];
      p[axis] = centre[axis] + sign * half;
      p[(axis + 1) % 3] = centre[(axis + 1) % 3] - half + ((float)i + 0.5f) * DAB_SPACING;
      p[(axis + 2) % 3] = centre[(axis + 2) % 3] - half + ((float)j + 0.5f) * DAB_SPACING;
      push_dab(d, p, normal, rgb);
    }
  }
}

static void scene_setup(void) {
  // The lighting pass, with every optional finish at rest and both consumer values at zero.
  splat_configure_post((Splat_Post){.dither = 1.0f, .smooth_light = 1.0f});
  uint8_t ramps[64][3];
  memset(ramps, 0, sizeof ramps);
  uint32_t palette[1 + HUE_N * 3] = {palette_rgb((const uint8_t[3]){30, 34, 44})};
  for (int h = 0; h < HUE_N; h++) for (int t = 0; t < 3; t++) {
    palette[1 + h * 3 + t] = palette_rgb(g_tones[h][t]);
    for (int k = 0; k < 3; k++) ramps[1 + h * 3 + t][k] = (uint8_t)(1 + h * 3 + k);
  }
  splat_enable_sun(ramps);
  splat_init();

  Dabs dabs = {0};
  add_sphere(&dabs, (const float[3]){-1.6f, 1.1f, 0.4f}, 1.1f, dab_rgb(g_tones[HUE_SPHERE][1]));
  add_cube(&dabs, (const float[3]){1.0f, 0.75f, -1.2f}, 0.75f, dab_rgb(g_tones[HUE_CUBE][1]));
  Splat_Cloud cloud = {.count = dabs.count, .pal_n = 1 + HUE_N * 3, .radius = SCENE_RADIUS, .data = dabs.rows};
  memcpy(cloud.pal, palette, sizeof palette);
  g_view = splat_view_ortho(0.7853982f, 0.6154797f, (const float[3]){0.0f, 0.8f, 0.0f}, ART_WORLD, ART_W, ART_H,
                            SCENE_RADIUS, 0.03f);
  g_view.sky_tint[0] = g_view.sky_tint[1] = g_view.sky_tint[2] = 1.0f;
  g_view.lamp_height = 1.0f;
  splat_upload(&cloud, g_view.view);
  free(dabs.rows);

  // One local light between the solids: a 12 x 12 cell rectangle whose every cell lists it.
  enum { LAMP_CELLS = 12, LAMP_SIDE = 13 };
  static float lamps[LAMP_SIDE * LAMP_SIDE * 4];
  lamps[0] = -6; lamps[1] = -6; lamps[2] = LAMP_CELLS; lamps[3] = LAMP_CELLS;
  const int lamp_at = 1 + LAMP_CELLS * LAMP_CELLS;
  for (int cell = 0; cell < LAMP_CELLS * LAMP_CELLS; cell++) {
    lamps[(1 + cell) * 4] = (float)lamp_at;
    lamps[(1 + cell) * 4 + 1] = 1;
  }
  lamps[lamp_at * 4] = -0.2f; lamps[lamp_at * 4 + 1] = 1.4f; lamps[lamp_at * 4 + 2] = 3.5f;
  lamps[lamp_at * 4 + 3] = (float)0xffb060;
  splat_set_lights(lamps, LAMP_SIDE);

  // Ground: two triangles of an art surface in the ground hue.
  ArtSurfaceVertex ground[6];
  const float corner[6][2] = {{-6, -6}, {6, -6}, {6, 6}, {-6, -6}, {6, 6}, {-6, 6}};
  for (int i = 0; i < 6; i++) {
    ground[i] = (ArtSurfaceVertex){.position = {corner[i][0], 0.0f, corner[i][1]}};
    for (int t = 0; t < 3; t++) memcpy(ground[i].tones[t], g_tones[HUE_GROUND][t], 3);
    memcpy(ground[i].tones[3], g_tones[HUE_GROUND][2], 3);
  }
  ArtSurface *surface = artsurface_create(ground, 6);
  artsurface_pose(surface, 0.0f, 0.0f, 0.0f, true);

  // An art mesh box with its three swatches in the box hue.
  Artmesh_Batch *box = artmesh_create_box();
  Artmesh_Instance placed = {.transform = {{1.2f, 0, 0, 0.6f}, {0, 0.9f, 0, 0.45f}, {0, 0, 1.2f, 1.8f}}};
  for (int t = 0; t < 3; t++) {
    memcpy(placed.swatch[t], g_tones[HUE_BOX][t == 0 ? 2 : t == 1 ? 1 : 0], 3);
    placed.swatch[t][3] = 255;
  }
  artmesh_instances(box, &placed, 1);
}

static void scene_frame(void) {
  g_view.sky_phase = atomic_load(&g_sun_phase);
  splat_set_view(&g_view);
  splat_render_offscreen();
}

static void scene_composite(void) { splat_composite(SPLAT_SHOW_ART); }

static JSValue js_scene_sun(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  double phase;
  if (argc < 1 || JS_ToFloat64(ctx, &phase, argv[0])) return JS_ThrowTypeError(ctx, "neutralScene.sun: phase required");
  if (!(phase >= 0.0 && phase <= 1.0)) return JS_ThrowRangeError(ctx, "neutralScene.sun: phase must be in [0, 1]");
  atomic_store(&g_sun_phase, (float)phase);
  return JS_UNDEFINED;
}

static JSValue js_scene_stats(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  (void)argc;
  (void)argv;
  const Splat_Stats st = splat_stats();
  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "splats", JS_NewInt64(ctx, st.splats));
  JS_SetPropertyStr(ctx, obj, "splats_drawn", JS_NewInt64(ctx, (int64_t)st.pass_splats[1]));
  JS_SetPropertyStr(ctx, obj, "art_w", JS_NewInt32(ctx, st.art_w));
  JS_SetPropertyStr(ctx, obj, "art_h", JS_NewInt32(ctx, st.art_h));
  JS_SetPropertyStr(ctx, obj, "scale", JS_NewInt32(ctx, st.scale));
  return obj;
}

// Saves the next rendered frame as a PNG.
static JSValue js_host_screenshot(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  const char *path = argc >= 1 ? JS_ToCString(ctx, argv[0]) : NULL;
  if (!path) return JS_ThrowTypeError(ctx, "testHost.screenshot: path required");
  int rejected = screenshot_request(path);
  JS_FreeCString(ctx, path);
  if (rejected) return JS_ThrowInternalError(ctx, "testHost.screenshot: path rejected");
  return JS_UNDEFINED;
}

static void neutral_register_bindings(JSContext *js_ctx) {
  js_init_loader_module(js_ctx);
  js_init_diag_module(js_ctx);
  js_init_engine_module(js_ctx);

  JSValue global = JS_GetGlobalObject(js_ctx);
  JSValue scene = JS_NewObject(js_ctx);
  JS_SetPropertyStr(js_ctx, scene, "sun", JS_NewCFunction(js_ctx, js_scene_sun, "sun", 1));
  JS_SetPropertyStr(js_ctx, scene, "stats", JS_NewCFunction(js_ctx, js_scene_stats, "stats", 0));
  JS_SetPropertyStr(js_ctx, global, "neutralScene", scene);
  JSValue host = JS_NewObject(js_ctx);
  JS_SetPropertyStr(js_ctx, host, "screenshot", JS_NewCFunction(js_ctx, js_host_screenshot, "screenshot", 1));
  JS_SetPropertyStr(js_ctx, global, "testHost", host);
  JS_FreeValue(js_ctx, global);
}

int main(int argc, char *argv[]) {
  Engine_Config cfg = {
      .window_title = "splat-neutral",
      .window_w = 640,
      .window_h = 360,
      .default_run_mode = "shot",
      .disable_default_camera_controls = true,
      .on_render_ready = scene_setup,
      .on_pre_pass_render = scene_frame,
      .on_post_mesh_render = scene_composite,
      .register_main_js_bindings = neutral_register_bindings,
      .register_render_js_bindings = neutral_register_bindings,
  };
  Arc_Engine *eng = arc_engine_create(&cfg, argc, argv);
  if (!eng) return 1;
  return arc_engine_run(eng);
}

#include "scene3d.h"

#include "../engine_host.h"
#include "../utils/utils.h"
#include "../../log.h"
#include "../../../external/sokol/c/sokol_gfx.h"
#include "scene3d_shader.h"

#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define SHADOW_MAP_SIZE 2048

typedef struct {
  float m[16];
  float color[4];
} Instance;

static struct {
  bool ready;
  sg_buffer cube;
  sg_buffer instances;  // appended to twice a frame: camera set, then shadow set
  sg_pipeline lit_pipeline;
  sg_pipeline shadow_pipeline;
  sg_image shadow_image;
  sg_view shadow_attachment;
  sg_view shadow_texture;
  sg_sampler shadow_sampler;
  Instance *staging;

  // Frame results, written by scene3d_prepare and read by scene3d_draw (same thread).
  int lit_offset, lit_count;
  float view_proj[16], light_view_proj[16];
  bool shadows_on;

  pthread_mutex_t lock;  // guards everything below
  Scene3D_Box *boxes;
  int box_count;
  float eye[3], target[3], fov_y, near_z, far_z;
  float sun_dir[3], sun_color[3], ambient;
  float shadow_half;
  Scene3D_Stats stats;
} S = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .eye = {8.0f, 6.0f, 10.0f},
    .target = {0.0f, 0.0f, 0.0f},
    .fov_y = 55.0f,
    .near_z = 0.1f,
    .far_z = 500.0f,
    .sun_dir = {0.4f, 0.8f, 0.3f},
    .sun_color = {0.75f, 0.75f, 0.75f},
    .ambient = 0.3f,
    .shadow_half = 40.0f,
};

// ---------------------------------------------------------------------------
// Column-major 4x4 matrices: m[column * 4 + row]. Clip depth runs from 0 to 1.

static void mat4_mul(const float a[16], const float b[16], float out[16]) {
  float r[16];
  for (int c = 0; c < 4; c++)
    for (int row = 0; row < 4; row++) {
      float sum = 0.0f;
      for (int k = 0; k < 4; k++) sum += a[k * 4 + row] * b[c * 4 + k];
      r[c * 4 + row] = sum;
    }
  memcpy(out, r, sizeof(r));
}

static void vec3_normalize(float v[3]) {
  float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (len > 0.0f) { v[0] /= len; v[1] /= len; v[2] /= len; }
}

static void vec3_cross(const float a[3], const float b[3], float out[3]) {
  out[0] = a[1] * b[2] - a[2] * b[1];
  out[1] = a[2] * b[0] - a[0] * b[2];
  out[2] = a[0] * b[1] - a[1] * b[0];
}

static void mat4_look_at(const float eye[3], const float target[3], float out[16]) {
  float f[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
  vec3_normalize(f);
  // Looking straight up or down: any horizontal axis serves as "up".
  const float up_y[3] = {0.0f, 1.0f, 0.0f}, up_z[3] = {0.0f, 0.0f, 1.0f};
  const float *up = fabsf(f[1]) > 0.999f ? up_z : up_y;
  float s[3], u[3];
  vec3_cross(f, up, s);
  vec3_normalize(s);
  vec3_cross(s, f, u);
  const float m[16] = {
      s[0], u[0], -f[0], 0.0f,
      s[1], u[1], -f[1], 0.0f,
      s[2], u[2], -f[2], 0.0f,
      -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]),
      -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]),
      f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2],
      1.0f,
  };
  memcpy(out, m, sizeof(m));
}

static void mat4_perspective(float fov_y_radians, float aspect, float near_z, float far_z, float out[16]) {
  const float f = 1.0f / tanf(fov_y_radians * 0.5f);
  memset(out, 0, sizeof(float) * 16);
  out[0] = f / aspect;
  out[5] = f;
  out[10] = far_z / (near_z - far_z);
  out[11] = -1.0f;
  out[14] = near_z * far_z / (near_z - far_z);
}

static void mat4_ortho(float half_w, float half_h, float near_z, float far_z, float out[16]) {
  memset(out, 0, sizeof(float) * 16);
  out[0] = 1.0f / half_w;
  out[5] = 1.0f / half_h;
  out[10] = 1.0f / (near_z - far_z);
  out[14] = near_z / (near_z - far_z);
  out[15] = 1.0f;
}

// The six planes of a view-projection matrix, normals pointing inwards, normalised.
static void frustum_planes(const float m[16], float planes[6][4]) {
#define ROW(r, c) m[(c) * 4 + (r)]
  for (int c = 0; c < 4; c++) {
    planes[0][c] = ROW(3, c) + ROW(0, c);  // left
    planes[1][c] = ROW(3, c) - ROW(0, c);  // right
    planes[2][c] = ROW(3, c) + ROW(1, c);  // bottom
    planes[3][c] = ROW(3, c) - ROW(1, c);  // top
    planes[4][c] = ROW(2, c);              // near (clip z >= 0)
    planes[5][c] = ROW(3, c) - ROW(2, c);  // far
  }
#undef ROW
  for (int i = 0; i < 6; i++) {
    float len = sqrtf(planes[i][0] * planes[i][0] + planes[i][1] * planes[i][1] + planes[i][2] * planes[i][2]);
    if (len > 0.0f)
      for (int c = 0; c < 4; c++) planes[i][c] /= len;
  }
}

static bool sphere_in_frustum(const float planes[6][4], const float c[3], float radius) {
  for (int i = 0; i < 6; i++)
    if (planes[i][0] * c[0] + planes[i][1] * c[1] + planes[i][2] * c[2] + planes[i][3] < -radius) return false;
  return true;
}

static void box_instance(const Scene3D_Box *b, Instance *out) {
  float x = b->quat[0], y = b->quat[1], z = b->quat[2], w = b->quat[3];
  if (x == 0.0f && y == 0.0f && z == 0.0f && w == 0.0f) w = 1.0f;
  const float sx = b->half[0], sy = b->half[1], sz = b->half[2];
  float *m = out->m;
  m[0] = (1.0f - 2.0f * (y * y + z * z)) * sx;
  m[1] = (2.0f * (x * y + z * w)) * sx;
  m[2] = (2.0f * (x * z - y * w)) * sx;
  m[3] = 0.0f;
  m[4] = (2.0f * (x * y - z * w)) * sy;
  m[5] = (1.0f - 2.0f * (x * x + z * z)) * sy;
  m[6] = (2.0f * (y * z + x * w)) * sy;
  m[7] = 0.0f;
  m[8] = (2.0f * (x * z + y * w)) * sz;
  m[9] = (2.0f * (y * z - x * w)) * sz;
  m[10] = (1.0f - 2.0f * (x * x + y * y)) * sz;
  m[11] = 0.0f;
  m[12] = b->pos[0];
  m[13] = b->pos[1];
  m[14] = b->pos[2];
  m[15] = 1.0f;
  memcpy(out->color, b->color, sizeof(out->color));
}

// ---------------------------------------------------------------------------

void scene3d_init(void) {
  if (S.ready) return;

  // Unit cube from -1 to 1: position and normal, 36 vertices, counter-clockwise from outside.
  static float cube[36 * 6];
  float *v = cube;
  static const float corner[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
  for (int axis = 0; axis < 3; axis++)
    for (int side = 0; side < 2; side++) {
      const float sign = side == 0 ? 1.0f : -1.0f;
      const int a = (axis + 1) % 3, b = (axis + 2) % 3;
      for (int i = 0; i < 6; i++) {
        float p[3], n[3] = {0, 0, 0};
        p[axis] = sign;
        p[a] = sign > 0 ? corner[i][0] : corner[i][1];
        p[b] = sign > 0 ? corner[i][1] : corner[i][0];
        n[axis] = sign;
        memcpy(v, p, sizeof(p));
        memcpy(v + 3, n, sizeof(n));
        v += 6;
      }
    }
  S.cube = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(cube), .label = "scene3d-cube"});
  S.instances = sg_make_buffer(&(sg_buffer_desc){
      .usage.stream_update = true,
      .size = 2 * SCENE3D_MAX_BOXES * sizeof(Instance),
      .label = "scene3d-instances",
  });
  S.staging = malloc(SCENE3D_MAX_BOXES * sizeof(Instance));

  S.shadow_image = sg_make_image(&(sg_image_desc){
      .usage = {.depth_stencil_attachment = true},
      .width = SHADOW_MAP_SIZE,
      .height = SHADOW_MAP_SIZE,
      .pixel_format = SG_PIXELFORMAT_DEPTH,
      .sample_count = 1,
      .label = "scene3d-shadow-map",
  });
  S.shadow_attachment = sg_make_view(&(sg_view_desc){.depth_stencil_attachment = {.image = S.shadow_image}});
  S.shadow_texture = sg_make_view(&(sg_view_desc){.texture = {.image = S.shadow_image}});
  S.shadow_sampler = sg_make_sampler(&(sg_sampler_desc){
      .min_filter = SG_FILTER_LINEAR,
      .mag_filter = SG_FILTER_LINEAR,
      .wrap_u = SG_WRAP_CLAMP_TO_EDGE,
      .wrap_v = SG_WRAP_CLAMP_TO_EDGE,
      .compare = SG_COMPAREFUNC_LESS_EQUAL,
      .label = "scene3d-shadow-sampler",
  });

  S.lit_pipeline = sg_make_pipeline(&(sg_pipeline_desc){
      .shader = sg_make_shader(scene3d_shader_desc(engine_shader_backend())),
      .layout = {
          .buffers = {[0] = {.stride = 6 * sizeof(float)},
                      [1] = {.stride = sizeof(Instance), .step_func = SG_VERTEXSTEP_PER_INSTANCE}},
          .attrs = {
              [ATTR_scene3d_position] = {.format = SG_VERTEXFORMAT_FLOAT3, .buffer_index = 0, .offset = 0},
              [ATTR_scene3d_normal] = {.format = SG_VERTEXFORMAT_FLOAT3, .buffer_index = 0, .offset = 12},
              [ATTR_scene3d_inst_m0] = {.format = SG_VERTEXFORMAT_FLOAT4, .buffer_index = 1, .offset = 0},
              [ATTR_scene3d_inst_m1] = {.format = SG_VERTEXFORMAT_FLOAT4, .buffer_index = 1, .offset = 16},
              [ATTR_scene3d_inst_m2] = {.format = SG_VERTEXFORMAT_FLOAT4, .buffer_index = 1, .offset = 32},
              [ATTR_scene3d_inst_m3] = {.format = SG_VERTEXFORMAT_FLOAT4, .buffer_index = 1, .offset = 48},
              [ATTR_scene3d_inst_color] = {.format = SG_VERTEXFORMAT_FLOAT4, .buffer_index = 1, .offset = 64},
          },
      },
      .depth = {.compare = SG_COMPAREFUNC_LESS_EQUAL, .write_enabled = true},
      .cull_mode = SG_CULLMODE_BACK,
      .face_winding = SG_FACEWINDING_CCW,
      .label = "scene3d-lit",
  });
  S.shadow_pipeline = sg_make_pipeline(&(sg_pipeline_desc){
      .shader = sg_make_shader(scene3d_shadow_shader_desc(engine_shader_backend())),
      .layout = {
          .buffers = {[0] = {.stride = 6 * sizeof(float)},
                      [1] = {.stride = sizeof(Instance), .step_func = SG_VERTEXSTEP_PER_INSTANCE}},
          .attrs = {
              [ATTR_scene3d_shadow_position] = {.format = SG_VERTEXFORMAT_FLOAT3, .buffer_index = 0, .offset = 0},
              [ATTR_scene3d_shadow_inst_m0] = {.format = SG_VERTEXFORMAT_FLOAT4, .buffer_index = 1, .offset = 0},
              [ATTR_scene3d_shadow_inst_m1] = {.format = SG_VERTEXFORMAT_FLOAT4, .buffer_index = 1, .offset = 16},
              [ATTR_scene3d_shadow_inst_m2] = {.format = SG_VERTEXFORMAT_FLOAT4, .buffer_index = 1, .offset = 32},
              [ATTR_scene3d_shadow_inst_m3] = {.format = SG_VERTEXFORMAT_FLOAT4, .buffer_index = 1, .offset = 48},
          },
      },
      .depth = {
          .pixel_format = SG_PIXELFORMAT_DEPTH,
          .compare = SG_COMPAREFUNC_LESS_EQUAL,
          .write_enabled = true,
          .bias = 2.0f,
          .bias_slope_scale = 2.5f,
      },
      .colors[0].pixel_format = SG_PIXELFORMAT_NONE,
      .color_count = 0,
      .sample_count = 1,
      .cull_mode = SG_CULLMODE_BACK,
      .face_winding = SG_FACEWINDING_CCW,
      .label = "scene3d-shadow",
  });
  S.ready = true;
}

void scene3d_shutdown(void) {
  if (!S.ready) return;
  S.ready = false;
  sg_destroy_pipeline(S.lit_pipeline);
  sg_destroy_pipeline(S.shadow_pipeline);
  sg_destroy_sampler(S.shadow_sampler);
  sg_destroy_view(S.shadow_texture);
  sg_destroy_view(S.shadow_attachment);
  sg_destroy_image(S.shadow_image);
  sg_destroy_buffer(S.instances);
  sg_destroy_buffer(S.cube);
  free(S.staging);
  S.staging = NULL;
  pthread_mutex_lock(&S.lock);
  free(S.boxes);
  S.boxes = NULL;
  S.box_count = 0;
  pthread_mutex_unlock(&S.lock);
}

void scene3d_set_camera(const float eye[3], const float target[3], float fov_y_degrees, float near_z, float far_z) {
  pthread_mutex_lock(&S.lock);
  memcpy(S.eye, eye, sizeof(S.eye));
  memcpy(S.target, target, sizeof(S.target));
  if (fov_y_degrees > 0.0f) S.fov_y = fov_y_degrees;
  if (near_z > 0.0f) S.near_z = near_z;
  if (far_z > S.near_z) S.far_z = far_z;
  pthread_mutex_unlock(&S.lock);
}

void scene3d_set_sun(const float dir[3], const float color[3], float ambient) {
  pthread_mutex_lock(&S.lock);
  memcpy(S.sun_dir, dir, sizeof(S.sun_dir));
  memcpy(S.sun_color, color, sizeof(S.sun_color));
  S.ambient = ambient;
  pthread_mutex_unlock(&S.lock);
}

void scene3d_set_shadow_range(float half_size) {
  pthread_mutex_lock(&S.lock);
  S.shadow_half = half_size > 0.0f ? half_size : 0.0f;
  pthread_mutex_unlock(&S.lock);
}

bool scene3d_set_boxes(const Scene3D_Box *boxes, int count) {
  if (count < 0 || count > SCENE3D_MAX_BOXES) {
    LOG_ERROR("[scene3d] %d boxes refused: the limit is %d\n", count, SCENE3D_MAX_BOXES);
    return false;
  }
  Scene3D_Box *copy = NULL;
  if (count > 0) {
    copy = malloc((size_t)count * sizeof(Scene3D_Box));
    memcpy(copy, boxes, (size_t)count * sizeof(Scene3D_Box));
  }
  pthread_mutex_lock(&S.lock);
  Scene3D_Box *old = S.boxes;
  S.boxes = copy;
  S.box_count = count;
  pthread_mutex_unlock(&S.lock);
  free(old);
  return true;
}

Scene3D_Stats scene3d_stats(void) {
  pthread_mutex_lock(&S.lock);
  Scene3D_Stats stats = S.stats;
  pthread_mutex_unlock(&S.lock);
  return stats;
}

// Fills the staging array with the instances of the boxes inside `planes`; returns how many.
static int collect(const float planes[6][4]) {
  int n = 0;
  for (int i = 0; i < S.box_count; i++) {
    const Scene3D_Box *b = &S.boxes[i];
    const float radius = sqrtf(b->half[0] * b->half[0] + b->half[1] * b->half[1] + b->half[2] * b->half[2]);
    if (!sphere_in_frustum(planes, b->pos, radius)) continue;
    box_instance(b, &S.staging[n++]);
  }
  return n;
}

void scene3d_prepare(void) {
  if (!S.ready) return;
  const double t0 = seconds_since_init();
  pthread_mutex_lock(&S.lock);

  float view[16], proj[16], planes[6][4];
  mat4_look_at(S.eye, S.target, view);
  mat4_perspective(S.fov_y * 3.14159265f / 180.0f,
                   (float)engine_surface_width() / (float)engine_surface_height(), S.near_z, S.far_z, proj);
  mat4_mul(proj, view, S.view_proj);
  frustum_planes(S.view_proj, planes);
  S.lit_count = collect(planes);
  S.lit_offset = S.lit_count > 0
      ? sg_append_buffer(S.instances, &(sg_range){.ptr = S.staging, .size = (size_t)S.lit_count * sizeof(Instance)})
      : 0;

  S.shadows_on = S.shadow_half > 0.0f && S.box_count > 0;
  int shadow_count = 0, shadow_offset = 0;
  if (S.shadows_on) {
    // An orthographic box around the camera target, looking down the sun direction.
    float dir[3] = {S.sun_dir[0], S.sun_dir[1], S.sun_dir[2]};
    vec3_normalize(dir);
    const float depth = S.shadow_half * 4.0f;
    const float light_eye[3] = {S.target[0] + dir[0] * depth * 0.5f, S.target[1] + dir[1] * depth * 0.5f,
                                S.target[2] + dir[2] * depth * 0.5f};
    float light_view[16], light_proj[16];
    mat4_look_at(light_eye, S.target, light_view);
    mat4_ortho(S.shadow_half, S.shadow_half, 0.0f, depth, light_proj);
    mat4_mul(light_proj, light_view, S.light_view_proj);
    frustum_planes(S.light_view_proj, planes);
    shadow_count = collect(planes);
    if (shadow_count > 0)
      shadow_offset = sg_append_buffer(S.instances, &(sg_range){.ptr = S.staging, .size = (size_t)shadow_count * sizeof(Instance)});
  }

  S.stats.boxes = S.box_count;
  S.stats.drawn = S.lit_count;
  S.stats.shadow_casters = shadow_count;
  const bool shadows_on = S.shadows_on;
  pthread_mutex_unlock(&S.lock);

  if (shadows_on) {
    sg_begin_pass(&(sg_pass){
        .action = {.depth = {.load_action = SG_LOADACTION_CLEAR, .store_action = SG_STOREACTION_STORE, .clear_value = 1.0f}},
        .attachments = {.depth_stencil = S.shadow_attachment},
        .label = "scene3d-shadow-pass",
    });
    if (shadow_count > 0) {
      scene3d_shadow_params_t params;
      memcpy(params.light_view_proj, S.light_view_proj, sizeof(params.light_view_proj));
      sg_apply_pipeline(S.shadow_pipeline);
      sg_apply_bindings(&(sg_bindings){
          .vertex_buffers = {[0] = S.cube, [1] = S.instances},
          .vertex_buffer_offsets = {[1] = shadow_offset},
      });
      sg_apply_uniforms(UB_scene3d_shadow_params, &SG_RANGE(params));
      sg_draw(0, 36, shadow_count);
    }
    sg_end_pass();
  }

  const float ms = (float)((seconds_since_init() - t0) * 1000.0);
  pthread_mutex_lock(&S.lock);
  S.stats.prepare_ms = ms;
  pthread_mutex_unlock(&S.lock);
}

void scene3d_draw(void) {
  if (!S.ready || S.lit_count <= 0) return;

  scene3d_vs_params_t vs;
  scene3d_fs_params_t fs;
  memcpy(vs.view_proj, S.view_proj, sizeof(vs.view_proj));
  memcpy(vs.light_view_proj, S.light_view_proj, sizeof(vs.light_view_proj));
  pthread_mutex_lock(&S.lock);
  float dir[3] = {S.sun_dir[0], S.sun_dir[1], S.sun_dir[2]};
  vec3_normalize(dir);
  fs.sun_dir[0] = dir[0];
  fs.sun_dir[1] = dir[1];
  fs.sun_dir[2] = dir[2];
  fs.sun_dir[3] = S.shadows_on ? 1.0f : 0.0f;
  fs.sun_color[0] = S.sun_color[0];
  fs.sun_color[1] = S.sun_color[1];
  fs.sun_color[2] = S.sun_color[2];
  fs.sun_color[3] = S.ambient;
  pthread_mutex_unlock(&S.lock);
  fs.shadow_info[0] = 1.0f / (float)SHADOW_MAP_SIZE;
  fs.shadow_info[1] = fs.shadow_info[2] = fs.shadow_info[3] = 0.0f;

  sg_apply_pipeline(S.lit_pipeline);
  sg_apply_bindings(&(sg_bindings){
      .vertex_buffers = {[0] = S.cube, [1] = S.instances},
      .vertex_buffer_offsets = {[1] = S.lit_offset},
      .views[VIEW_shadow_map] = S.shadow_texture,
      .samplers[SMP_shadow_smp] = S.shadow_sampler,
  });
  sg_apply_uniforms(UB_scene3d_vs_params, &SG_RANGE(vs));
  sg_apply_uniforms(UB_scene3d_fs_params, &SG_RANGE(fs));
  sg_draw(0, 36, S.lit_count);
}

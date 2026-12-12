#include "scene3d_bindings.h"
#include "bedrock/scene3d/scene3d.h"

#include <stdint.h>

#define BOX_FLOATS ((int)(sizeof(Scene3D_Box) / sizeof(float)))

static int read_floats(JSContext *ctx, JSValueConst *argv, int count, float *out) {
  for (int i = 0; i < count; i++) {
    double d;
    if (JS_ToFloat64(ctx, &d, argv[i])) return -1;
    out[i] = (float)d;
  }
  return 0;
}

// scene3d.set_camera(eyeX, eyeY, eyeZ, targetX, targetY, targetZ, [fovYDegrees, near, far])
static JSValue js_set_camera(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  if (argc != 6 && argc != 9)
    return JS_ThrowTypeError(ctx, "scene3d.set_camera(eyeX, eyeY, eyeZ, targetX, targetY, targetZ, [fovYDegrees, near, far])");
  float v[9] = {0};
  if (read_floats(ctx, argv, argc, v)) return JS_EXCEPTION;
  scene3d_set_camera(&v[0], &v[3], v[6], v[7], v[8]);
  return JS_UNDEFINED;
}

// scene3d.set_sun(dirX, dirY, dirZ, r, g, b, ambient): dir points towards the sun
static JSValue js_set_sun(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  if (argc != 7) return JS_ThrowTypeError(ctx, "scene3d.set_sun(dirX, dirY, dirZ, r, g, b, ambient)");
  float v[7];
  if (read_floats(ctx, argv, 7, v)) return JS_EXCEPTION;
  scene3d_set_sun(&v[0], &v[3], v[6]);
  return JS_UNDEFINED;
}

static JSValue js_set_shadow_range(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  float half;
  if (argc != 1 || read_floats(ctx, argv, 1, &half)) return JS_ThrowTypeError(ctx, "scene3d.set_shadow_range(halfSize)");
  scene3d_set_shadow_range(half);
  return JS_UNDEFINED;
}

// scene3d.set_boxes(Float32Array, count): BOX_FLOATS floats per box in the order
// pos xyz, half extents xyz, rotation quaternion xyzw, colour rgba. Replaces the scene.
static JSValue js_set_boxes(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  int32_t count;
  if (argc != 2 || JS_ToInt32(ctx, &count, argv[1]))
    return JS_ThrowTypeError(ctx, "scene3d.set_boxes(Float32Array, count)");
  size_t offset, length, element;
  JSValue buffer = JS_GetTypedArrayBuffer(ctx, argv[0], &offset, &length, &element);
  if (JS_IsException(buffer)) return JS_EXCEPTION;
  size_t size;
  uint8_t *bytes = JS_GetArrayBuffer(ctx, &size, buffer);
  JS_FreeValue(ctx, buffer);
  if (!bytes || element != sizeof(float))
    return JS_ThrowTypeError(ctx, "scene3d.set_boxes: a Float32Array is required");
  if (count < 0 || (size_t)count * sizeof(Scene3D_Box) > length)
    return JS_ThrowRangeError(ctx, "scene3d.set_boxes: %d boxes need %d floats, the array holds %d", count,
                              count * BOX_FLOATS, (int)(length / sizeof(float)));
  if (!scene3d_set_boxes((const Scene3D_Box *)(bytes + offset), count))
    return JS_ThrowRangeError(ctx, "scene3d.set_boxes: %d boxes exceed the limit of %d", count, SCENE3D_MAX_BOXES);
  return JS_UNDEFINED;
}

static JSValue js_stats(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val; (void)argc; (void)argv;
  Scene3D_Stats s = scene3d_stats();
  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "boxes", JS_NewInt32(ctx, s.boxes));
  JS_SetPropertyStr(ctx, obj, "drawn", JS_NewInt32(ctx, s.drawn));
  JS_SetPropertyStr(ctx, obj, "shadow_casters", JS_NewInt32(ctx, s.shadow_casters));
  JS_SetPropertyStr(ctx, obj, "prepare_ms", JS_NewFloat64(ctx, s.prepare_ms));
  return obj;
}

int js_init_scene3d_module(JSContext *ctx) {
  JSValue global = JS_GetGlobalObject(ctx);
  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "set_camera", JS_NewCFunction(ctx, js_set_camera, "set_camera", 9));
  JS_SetPropertyStr(ctx, obj, "set_sun", JS_NewCFunction(ctx, js_set_sun, "set_sun", 7));
  JS_SetPropertyStr(ctx, obj, "set_shadow_range", JS_NewCFunction(ctx, js_set_shadow_range, "set_shadow_range", 1));
  JS_SetPropertyStr(ctx, obj, "set_boxes", JS_NewCFunction(ctx, js_set_boxes, "set_boxes", 2));
  JS_SetPropertyStr(ctx, obj, "stats", JS_NewCFunction(ctx, js_stats, "stats", 0));
  JS_SetPropertyStr(ctx, obj, "BOX_FLOATS", JS_NewInt32(ctx, BOX_FLOATS));
  JS_SetPropertyStr(ctx, obj, "MAX_BOXES", JS_NewInt32(ctx, SCENE3D_MAX_BOXES));
  JS_SetPropertyStr(ctx, global, "scene3d", obj);
  JS_FreeValue(ctx, global);
  return 0;
}

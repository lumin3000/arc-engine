#include "physics_bindings.h"
#include "bedrock/physics/physics.h"

#include <stdio.h>

static int floats(JSContext *ctx, JSValueConst *argv, int count, float *out) {
  for (int i = 0; i < count; i++) {
    double d;
    if (JS_ToFloat64(ctx, &d, argv[i])) return -1;
    out[i] = (float)d;
  }
  return 0;
}

static int body_id(JSContext *ctx, JSValueConst value, uint32_t *id) {
  return JS_ToUint32(ctx, id, value);
}

static JSValue float_array(JSContext *ctx, const float *v, int count) {
  JSValue arr = JS_NewArray(ctx);
  for (int i = 0; i < count; i++) JS_SetPropertyUint32(ctx, arr, (uint32_t)i, JS_NewFloat64(ctx, v[i]));
  return arr;
}

#define ARGS(n, usage) \
  (void)this_val;      \
  if (argc < (n)) return JS_ThrowTypeError(ctx, usage)

// physics.add_box(x, y, z, qx, qy, qz, qw, halfX, halfY, halfZ, moving, [density]) -> body id
static JSValue js_add_box(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(11, "physics.add_box(x, y, z, qx, qy, qz, qw, halfX, halfY, halfZ, moving, [density])");
  float v[10], density = 0.0f;
  if (floats(ctx, argv, 10, v) || (argc > 11 && floats(ctx, argv + 11, 1, &density))) return JS_EXCEPTION;
  return JS_NewUint32(ctx, physics_add_box(&v[0], &v[3], &v[7], JS_ToBool(ctx, argv[10]) > 0, density));
}

static JSValue js_remove_body(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(1, "physics.remove_body(body)");
  uint32_t id;
  if (body_id(ctx, argv[0], &id)) return JS_EXCEPTION;
  physics_remove_body(id);
  return JS_UNDEFINED;
}

static JSValue js_set_transform(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(8, "physics.set_transform(body, x, y, z, qx, qy, qz, qw)");
  uint32_t id;
  float v[7];
  if (body_id(ctx, argv[0], &id) || floats(ctx, argv + 1, 7, v)) return JS_EXCEPTION;
  physics_set_transform(id, &v[0], &v[3]);
  return JS_UNDEFINED;
}

// physics.get_transform(body) -> [x, y, z, qx, qy, qz, qw] or null
static JSValue js_get_transform(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(1, "physics.get_transform(body)");
  uint32_t id;
  float v[7];
  if (body_id(ctx, argv[0], &id)) return JS_EXCEPTION;
  if (!physics_get_transform(id, &v[0], &v[3])) return JS_NULL;
  return float_array(ctx, v, 7);
}

static JSValue js_set_velocity(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(4, "physics.set_velocity(body, x, y, z)");
  uint32_t id;
  float v[3];
  if (body_id(ctx, argv[0], &id) || floats(ctx, argv + 1, 3, v)) return JS_EXCEPTION;
  physics_set_velocity(id, v);
  return JS_UNDEFINED;
}

static JSValue js_add_impulse(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(4, "physics.add_impulse(body, x, y, z)");
  uint32_t id;
  float v[3];
  if (body_id(ctx, argv[0], &id) || floats(ctx, argv + 1, 3, v)) return JS_EXCEPTION;
  physics_add_impulse(id, v);
  return JS_UNDEFINED;
}

static JSValue js_is_active(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(1, "physics.is_active(body)");
  uint32_t id;
  if (body_id(ctx, argv[0], &id)) return JS_EXCEPTION;
  return JS_NewBool(ctx, physics_is_active(id));
}

// physics.set_sensor(body, sensor)
static JSValue js_set_sensor(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(2, "physics.set_sensor(body, sensor)");
  uint32_t id;
  if (body_id(ctx, argv[0], &id)) return JS_EXCEPTION;
  physics_set_sensor(id, JS_ToBool(ctx, argv[1]) > 0);
  return JS_UNDEFINED;
}

// physics.character_contacts(character) -> [body, ...] touched in the last step, sensors included
static JSValue js_character_contacts(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(1, "physics.character_contacts(character)");
  uint32_t id;
  if (body_id(ctx, argv[0], &id)) return JS_EXCEPTION;
  uint32_t bodies[64];
  const int count = physics_character_contacts(id, bodies, 64);
  JSValue list = JS_NewArray(ctx);
  for (int i = 0; i < count; i++) JS_SetPropertyUint32(ctx, list, (uint32_t)i, JS_NewUint32(ctx, bodies[i]));
  return list;
}

// physics.add_character(feetX, feetY, feetZ, radius, height) -> character id
static JSValue js_add_character(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(5, "physics.add_character(feetX, feetY, feetZ, radius, height)");
  float v[5];
  if (floats(ctx, argv, 5, v)) return JS_EXCEPTION;
  return JS_NewUint32(ctx, physics_add_character(v, v[3], v[4]));
}

static JSValue js_remove_character(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(1, "physics.remove_character(character)");
  uint32_t id;
  if (body_id(ctx, argv[0], &id)) return JS_EXCEPTION;
  physics_remove_character(id);
  return JS_UNDEFINED;
}

// physics.character_move(character, vx, vz, [jumpSpeed])
static JSValue js_character_move(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(3, "physics.character_move(character, vx, vz, [jumpSpeed])");
  uint32_t id;
  float v[3] = {0, 0, 0};
  if (body_id(ctx, argv[0], &id) || floats(ctx, argv + 1, argc > 3 ? 3 : 2, v)) return JS_EXCEPTION;
  physics_character_move(id, v[0], v[1], v[2]);
  return JS_UNDEFINED;
}

// physics.character_state(character) -> {x, y, z, on_ground, vx, vy, vz} or null
static JSValue js_character_state(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(1, "physics.character_state(character)");
  uint32_t id;
  float feet[3];
  bool on_ground = false;
  if (body_id(ctx, argv[0], &id)) return JS_EXCEPTION;
  if (!physics_character_state(id, feet, &on_ground)) return JS_NULL;
  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "x", JS_NewFloat64(ctx, feet[0]));
  JS_SetPropertyStr(ctx, obj, "y", JS_NewFloat64(ctx, feet[1]));
  JS_SetPropertyStr(ctx, obj, "z", JS_NewFloat64(ctx, feet[2]));
  JS_SetPropertyStr(ctx, obj, "on_ground", JS_NewBool(ctx, on_ground));
  float velocity[3] = {0, 0, 0};
  physics_character_velocity(id, velocity);
  JS_SetPropertyStr(ctx, obj, "vx", JS_NewFloat64(ctx, velocity[0]));
  JS_SetPropertyStr(ctx, obj, "vy", JS_NewFloat64(ctx, velocity[1]));
  JS_SetPropertyStr(ctx, obj, "vz", JS_NewFloat64(ctx, velocity[2]));
  return obj;
}

static JSValue js_character_teleport(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(4, "physics.character_teleport(character, feetX, feetY, feetZ)");
  uint32_t id;
  float v[3];
  if (body_id(ctx, argv[0], &id) || floats(ctx, argv + 1, 3, v)) return JS_EXCEPTION;
  physics_character_teleport(id, v);
  return JS_UNDEFINED;
}

// physics.character_set(character, feetX, feetY, feetZ, vx, vy, vz)
static JSValue js_character_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(7, "physics.character_set(character, feetX, feetY, feetZ, vx, vy, vz)");
  uint32_t id;
  float v[6];
  if (body_id(ctx, argv[0], &id) || floats(ctx, argv + 1, 6, v)) return JS_EXCEPTION;
  physics_character_set(id, &v[0], &v[3]);
  return JS_UNDEFINED;
}

// physics.update(seconds, [maxSteps = 4]) -> fixed steps run
static JSValue js_update(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(1, "physics.update(seconds, [maxSteps])");
  float seconds;
  int32_t max_steps = 4;
  if (floats(ctx, argv, 1, &seconds) || (argc > 1 && JS_ToInt32(ctx, &max_steps, argv[1]))) return JS_EXCEPTION;
  return JS_NewInt32(ctx, physics_update(seconds, max_steps));
}

static JSValue js_step_count(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val; (void)argc; (void)argv;
  return JS_NewFloat64(ctx, (double)physics_step_count());
}

// physics.raycast(ox, oy, oz, dx, dy, dz, maxDistance) -> {body, distance, point, normal} or null
static JSValue js_raycast(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(7, "physics.raycast(ox, oy, oz, dx, dy, dz, maxDistance)");
  float v[7];
  Physics_Ray_Hit hit;
  if (floats(ctx, argv, 7, v)) return JS_EXCEPTION;
  if (!physics_raycast(&v[0], &v[3], v[6], &hit)) return JS_NULL;
  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "body", JS_NewUint32(ctx, hit.body));
  JS_SetPropertyStr(ctx, obj, "distance", JS_NewFloat64(ctx, hit.distance));
  JS_SetPropertyStr(ctx, obj, "point", float_array(ctx, hit.point, 3));
  JS_SetPropertyStr(ctx, obj, "normal", float_array(ctx, hit.normal, 3));
  return obj;
}

// physics.state_hash() -> 16 hex digits
static JSValue js_state_hash(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val; (void)argc; (void)argv;
  char text[17];
  snprintf(text, sizeof(text), "%016llx", (unsigned long long)physics_state_hash());
  return JS_NewString(ctx, text);
}

static JSValue js_stats(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val; (void)argc; (void)argv;
  Physics_Stats s = physics_stats();
  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "bodies", JS_NewInt32(ctx, s.bodies));
  JS_SetPropertyStr(ctx, obj, "active_bodies", JS_NewInt32(ctx, s.active_bodies));
  JS_SetPropertyStr(ctx, obj, "characters", JS_NewInt32(ctx, s.characters));
  JS_SetPropertyStr(ctx, obj, "last_step_ms", JS_NewFloat64(ctx, s.last_step_ms));
  return obj;
}

static JSValue js_reset(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)ctx; (void)this_val; (void)argc; (void)argv;
  physics_reset();
  return JS_UNDEFINED;
}

static JSValue js_set_gravity(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  ARGS(3, "physics.set_gravity(x, y, z)");
  float v[3];
  if (floats(ctx, argv, 3, v)) return JS_EXCEPTION;
  physics_set_gravity(v[0], v[1], v[2]);
  return JS_UNDEFINED;
}

int js_init_physics_module(JSContext *ctx) {
  JSValue global = JS_GetGlobalObject(ctx);
  JSValue obj = JS_NewObject(ctx);
#define FN(name, fn, n) JS_SetPropertyStr(ctx, obj, name, JS_NewCFunction(ctx, fn, name, n))
  FN("add_box", js_add_box, 12);
  FN("remove_body", js_remove_body, 1);
  FN("set_transform", js_set_transform, 8);
  FN("get_transform", js_get_transform, 1);
  FN("set_velocity", js_set_velocity, 4);
  FN("add_impulse", js_add_impulse, 4);
  FN("is_active", js_is_active, 1);
  FN("set_sensor", js_set_sensor, 2);
  FN("character_contacts", js_character_contacts, 1);
  FN("add_character", js_add_character, 5);
  FN("remove_character", js_remove_character, 1);
  FN("character_move", js_character_move, 4);
  FN("character_state", js_character_state, 1);
  FN("character_teleport", js_character_teleport, 4);
  FN("character_set", js_character_set, 7);
  FN("update", js_update, 2);
  FN("step_count", js_step_count, 0);
  FN("raycast", js_raycast, 7);
  FN("state_hash", js_state_hash, 0);
  FN("stats", js_stats, 0);
  FN("reset", js_reset, 0);
  FN("set_gravity", js_set_gravity, 3);
#undef FN
  JS_SetPropertyStr(ctx, obj, "STEP_SECONDS", JS_NewFloat64(ctx, PHYSICS_STEP_SECONDS));
  JS_SetPropertyStr(ctx, global, "physics", obj);
  JS_FreeValue(ctx, global);
  return 0;
}

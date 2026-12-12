#include "physics.h"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <chrono>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

using namespace JPH;

namespace {

namespace Layers {
constexpr ObjectLayer FIXED = 0;
constexpr ObjectLayer MOVING = 1;
constexpr ObjectLayer COUNT = 2;
}  // namespace Layers

namespace BroadPhaseLayers {
constexpr BroadPhaseLayer FIXED(0);
constexpr BroadPhaseLayer MOVING(1);
constexpr uint COUNT = 2;
}  // namespace BroadPhaseLayers

class BroadPhaseLayers_ final : public BroadPhaseLayerInterface {
public:
  uint GetNumBroadPhaseLayers() const override { return BroadPhaseLayers::COUNT; }
  BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer layer) const override {
    return layer == Layers::FIXED ? BroadPhaseLayers::FIXED : BroadPhaseLayers::MOVING;
  }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
  const char *GetBroadPhaseLayerName(BroadPhaseLayer layer) const override {
    return layer == BroadPhaseLayers::FIXED ? "FIXED" : "MOVING";
  }
#endif
};

// Fixed things only meet moving things.
class ObjectVsBroadPhase final : public ObjectVsBroadPhaseLayerFilter {
public:
  bool ShouldCollide(ObjectLayer a, BroadPhaseLayer b) const override {
    return a == Layers::MOVING || b == BroadPhaseLayers::MOVING;
  }
};

class ObjectPair final : public ObjectLayerPairFilter {
public:
  bool ShouldCollide(ObjectLayer a, ObjectLayer b) const override {
    return a == Layers::MOVING || b == Layers::MOVING;
  }
};

struct Character_Slot {
  Ref<CharacterVirtual> character;
  float wanted_x = 0.0f, wanted_z = 0.0f, jump = 0.0f;
};

struct World {
  TempAllocatorMalloc temp;  // per-step scratch straight from the heap: no fixed budget to run out of
  JobSystemThreadPool jobs{cMaxPhysicsJobs, cMaxPhysicsBarriers,
                           (int)std::max(1u, std::min(8u, std::thread::hardware_concurrency()) - 1)};
  BroadPhaseLayers_ broad_phase_layers;
  ObjectVsBroadPhase object_vs_broad_phase;
  ObjectPair object_pair;
  PhysicsSystem system;
  std::map<uint32_t, Character_Slot> characters;  // ordered: characters update in id order
  uint32_t next_character = 1;
  float backlog = 0.0f;
  uint64_t steps = 0;
  float last_step_ms = 0.0f;

  World() {
    system.Init(131072, 0, 262144, 131072, broad_phase_layers, object_vs_broad_phase, object_pair);
  }
};

std::mutex g_lock;
World *g_world = nullptr;
bool g_types_registered = false;

inline Vec3 v3(const float v[3]) { return Vec3(v[0], v[1], v[2]); }
inline Quat quat(const float q[4]) {
  if (q[0] == 0.0f && q[1] == 0.0f && q[2] == 0.0f && q[3] == 0.0f) return Quat::sIdentity();
  return Quat(q[0], q[1], q[2], q[3]).Normalized();
}
inline void put(Vec3Arg v, float out[3]) { out[0] = v.GetX(); out[1] = v.GetY(); out[2] = v.GetZ(); }
inline void put(QuatArg q, float out[4]) { out[0] = q.GetX(); out[1] = q.GetY(); out[2] = q.GetZ(); out[3] = q.GetW(); }

void step_once(World &w) {
  const auto t0 = std::chrono::steady_clock::now();
  const float dt = PHYSICS_STEP_SECONDS;
  const Vec3 gravity = w.system.GetGravity();
  for (auto &entry : w.characters) {
    Character_Slot &slot = entry.second;
    CharacterVirtual &c = *slot.character;
    c.UpdateGroundVelocity();
    const bool grounded = c.GetGroundState() == CharacterVirtual::EGroundState::OnGround;
    Vec3 velocity;
    if (grounded) {
      velocity = c.GetGroundVelocity() + Vec3(slot.wanted_x, slot.jump > 0.0f ? slot.jump : 0.0f, slot.wanted_z);
    } else {
      velocity = Vec3(slot.wanted_x, c.GetLinearVelocity().GetY(), slot.wanted_z);
    }
    slot.jump = 0.0f;
    velocity += gravity * dt;
    c.SetLinearVelocity(velocity);
    CharacterVirtual::ExtendedUpdateSettings settings;
    c.ExtendedUpdate(dt, gravity, settings, w.system.GetDefaultBroadPhaseLayerFilter(Layers::MOVING),
                     w.system.GetDefaultLayerFilter(Layers::MOVING), BodyFilter(), ShapeFilter(), w.temp);
  }
  w.system.Update(dt, 1, &w.temp, &w.jobs);
  w.steps++;
  w.last_step_ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

void clear_world(World &w) {
  w.characters.clear();
  BodyIDVector ids;
  w.system.GetBodies(ids);
  BodyInterface &bi = w.system.GetBodyInterfaceNoLock();
  for (const BodyID &id : ids) {
    bi.RemoveBody(id);
    bi.DestroyBody(id);
  }
  w.backlog = 0.0f;
  w.steps = 0;
  w.next_character = 1;
}

}  // namespace

extern "C" {

void physics_init(void) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (g_world) return;
  if (!g_types_registered) {
    RegisterDefaultAllocator();
    Factory::sInstance = new Factory();
    RegisterTypes();
    g_types_registered = true;
  }
  g_world = new World();
}

void physics_shutdown(void) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return;
  clear_world(*g_world);
  delete g_world;
  g_world = nullptr;
}

void physics_reset(void) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return;
  // A fresh world, so body ids and internal state start the same way every time.
  clear_world(*g_world);
  delete g_world;
  g_world = new World();
}

void physics_set_gravity(float x, float y, float z) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (g_world) g_world->system.SetGravity(Vec3(x, y, z));
}

uint32_t physics_add_box(const float pos[3], const float q[4], const float half[3], bool moving, float density) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return 0;
  const Vec3 h(std::max(half[0], 0.005f), std::max(half[1], 0.005f), std::max(half[2], 0.005f));
  const float radius = std::min(cDefaultConvexRadius, 0.5f * h.ReduceMin());
  Ref<BoxShape> shape = new BoxShape(h, radius);
  shape->SetDensity(density > 0.0f ? density : 1000.0f);
  BodyCreationSettings settings(shape, RVec3(v3(pos)), quat(q), moving ? EMotionType::Dynamic : EMotionType::Static,
                                moving ? Layers::MOVING : Layers::FIXED);
  const BodyID id = g_world->system.GetBodyInterfaceNoLock().CreateAndAddBody(
      settings, moving ? EActivation::Activate : EActivation::DontActivate);
  return id.IsInvalid() ? 0 : id.GetIndexAndSequenceNumber();
}

void physics_remove_body(uint32_t body) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world || body == 0) return;
  BodyInterface &bi = g_world->system.GetBodyInterfaceNoLock();
  const BodyID id(body);
  if (!bi.IsAdded(id)) return;
  bi.RemoveBody(id);
  bi.DestroyBody(id);
}

void physics_set_transform(uint32_t body, const float pos[3], const float q[4]) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world || body == 0) return;
  BodyInterface &bi = g_world->system.GetBodyInterfaceNoLock();
  const BodyID id(body);
  if (bi.IsAdded(id)) bi.SetPositionAndRotation(id, RVec3(v3(pos)), quat(q), EActivation::Activate);
}

static bool read_transform(World &w, uint32_t body, float pos[3], float q[4]) {
  BodyInterface &bi = w.system.GetBodyInterfaceNoLock();
  const BodyID id(body);
  if (body == 0 || !bi.IsAdded(id)) return false;
  RVec3 p;
  Quat r;
  bi.GetPositionAndRotation(id, p, r);
  put(Vec3(p), pos);
  put(r, q);
  return true;
}

bool physics_get_transform(uint32_t body, float pos[3], float q[4]) {
  std::lock_guard<std::mutex> guard(g_lock);
  return g_world && read_transform(*g_world, body, pos, q);
}

void physics_get_transforms(const uint32_t *bodies, int count, float *out) {
  std::lock_guard<std::mutex> guard(g_lock);
  for (int i = 0; i < count; i++)
    if (!g_world || !read_transform(*g_world, bodies[i], out + i * 7, out + i * 7 + 3)) memset(out + i * 7, 0, 7 * sizeof(float));
}

void physics_set_velocity(uint32_t body, const float linear[3]) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world || body == 0) return;
  BodyInterface &bi = g_world->system.GetBodyInterfaceNoLock();
  const BodyID id(body);
  if (bi.IsAdded(id)) bi.SetLinearVelocity(id, v3(linear));
}

void physics_add_impulse(uint32_t body, const float impulse[3]) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world || body == 0) return;
  BodyInterface &bi = g_world->system.GetBodyInterfaceNoLock();
  const BodyID id(body);
  if (bi.IsAdded(id)) bi.AddImpulse(id, v3(impulse));
}

bool physics_is_active(uint32_t body) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world || body == 0) return false;
  BodyInterface &bi = g_world->system.GetBodyInterfaceNoLock();
  const BodyID id(body);
  return bi.IsAdded(id) && bi.IsActive(id);
}

uint32_t physics_add_character(const float feet[3], float radius, float height) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return 0;
  radius = std::max(radius, 0.05f);
  const float half_cylinder = std::max(0.5f * height - radius, 0.01f);
  Ref<CharacterVirtualSettings> settings = new CharacterVirtualSettings();
  settings->mShape = RotatedTranslatedShapeSettings(Vec3(0, half_cylinder + radius, 0), Quat::sIdentity(),
                                                    new CapsuleShape(half_cylinder, radius)).Create().Get();
  settings->mMaxSlopeAngle = DegreesToRadians(50.0f);
  settings->mSupportingVolume = Plane(Vec3::sAxisY(), -radius);
  Character_Slot slot;
  slot.character = new CharacterVirtual(settings, RVec3(v3(feet)), Quat::sIdentity(), 0, &g_world->system);
  const uint32_t id = g_world->next_character++;
  g_world->characters[id] = slot;
  return id;
}

void physics_remove_character(uint32_t character) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (g_world) g_world->characters.erase(character);
}

void physics_character_move(uint32_t character, float vx, float vz, float jump_speed) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return;
  auto it = g_world->characters.find(character);
  if (it == g_world->characters.end()) return;
  it->second.wanted_x = vx;
  it->second.wanted_z = vz;
  if (jump_speed > 0.0f) it->second.jump = jump_speed;
}

bool physics_character_state(uint32_t character, float feet[3], bool *on_ground) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return false;
  auto it = g_world->characters.find(character);
  if (it == g_world->characters.end()) return false;
  put(Vec3(it->second.character->GetPosition()), feet);
  if (on_ground) *on_ground = it->second.character->GetGroundState() == CharacterVirtual::EGroundState::OnGround;
  return true;
}

int physics_character_contacts(uint32_t character, uint32_t *bodies, int max) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return 0;
  auto it = g_world->characters.find(character);
  if (it == g_world->characters.end()) return 0;
  int count = 0;
  for (const auto &c : it->second.character->GetActiveContacts()) {
    // A sensor never "collides"; it counts when the character is inside it or on it.
    if (c.mBodyB.IsInvalid() || !(c.mHadCollision || (c.mIsSensorB && c.mDistance <= 0.0f))) continue;
    const uint32_t id = c.mBodyB.GetIndexAndSequenceNumber();
    bool seen = false;
    for (int i = 0; i < count && !seen; i++) seen = bodies[i] == id;
    if (!seen && count < max) bodies[count++] = id;
  }
  return count;
}

void physics_set_sensor(uint32_t body, bool sensor) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world || body == 0) return;
  BodyLockWrite lock(g_world->system.GetBodyLockInterfaceNoLock(), BodyID(body));
  if (lock.Succeeded()) lock.GetBody().SetIsSensor(sensor);
}

void physics_character_teleport(uint32_t character, const float feet[3]) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return;
  auto it = g_world->characters.find(character);
  if (it == g_world->characters.end()) return;
  it->second.character->SetPosition(RVec3(v3(feet)));
  it->second.character->SetLinearVelocity(Vec3::sZero());
}

bool physics_character_velocity(uint32_t character, float velocity[3]) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return false;
  auto it = g_world->characters.find(character);
  if (it == g_world->characters.end()) return false;
  put(it->second.character->GetLinearVelocity(), velocity);
  return true;
}

void physics_character_set(uint32_t character, const float feet[3], const float velocity[3]) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return;
  auto it = g_world->characters.find(character);
  if (it == g_world->characters.end()) return;
  World &w = *g_world;
  CharacterVirtual &c = *it->second.character;
  c.SetPosition(RVec3(v3(feet)));
  c.SetLinearVelocity(v3(velocity));
  c.RefreshContacts(w.system.GetDefaultBroadPhaseLayerFilter(Layers::MOVING), w.system.GetDefaultLayerFilter(Layers::MOVING),
                    BodyFilter(), ShapeFilter(), w.temp);
}

int physics_update(float seconds, int max_steps) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world || !(seconds > 0.0f)) return 0;
  World &w = *g_world;
  w.backlog += seconds;
  int steps = 0;
  // Half a millisecond of slack: sixty frames of 1/60 s must give sixty steps despite rounding.
  while (w.backlog >= PHYSICS_STEP_SECONDS - 0.0005f && steps < max_steps) {
    w.backlog -= PHYSICS_STEP_SECONDS;
    step_once(w);
    steps++;
  }
  if (w.backlog > PHYSICS_STEP_SECONDS) w.backlog = 0.0f;
  if (w.backlog < 0.0f) w.backlog = 0.0f;
  return steps;
}

uint64_t physics_step_count(void) {
  std::lock_guard<std::mutex> guard(g_lock);
  return g_world ? g_world->steps : 0;
}

bool physics_raycast(const float origin[3], const float dir[3], float max_distance, Physics_Ray_Hit *hit) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return false;
  Vec3 d = v3(dir);
  if (d.LengthSq() == 0.0f || !(max_distance > 0.0f)) return false;
  d = d.Normalized() * max_distance;
  const RRayCast ray(RVec3(v3(origin)), d);
  RayCastResult result;
  if (!g_world->system.GetNarrowPhaseQueryNoLock().CastRay(ray, result)) return false;
  if (hit) {
    const RVec3 point = ray.GetPointOnRay(result.mFraction);
    hit->body = result.mBodyID.GetIndexAndSequenceNumber();
    hit->distance = result.mFraction * max_distance;
    put(Vec3(point), hit->point);
    BodyLockRead lock(g_world->system.GetBodyLockInterfaceNoLock(), result.mBodyID);
    if (lock.Succeeded()) put(lock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point), hit->normal);
    else hit->normal[0] = hit->normal[1] = hit->normal[2] = 0.0f;
  }
  return true;
}

uint64_t physics_state_hash(void) {
  std::lock_guard<std::mutex> guard(g_lock);
  if (!g_world) return 0;
  uint64_t h = 1469598103934665603ull;
  auto mix = [&h](const void *data, size_t size) {
    const unsigned char *bytes = (const unsigned char *)data;
    for (size_t i = 0; i < size; i++) h = (h ^ bytes[i]) * 1099511628211ull;
  };
  BodyIDVector ids;
  g_world->system.GetBodies(ids);
  BodyInterface &bi = g_world->system.GetBodyInterfaceNoLock();
  for (const BodyID &id : ids) {
    float v[13];
    RVec3 p;
    Quat r;
    bi.GetPositionAndRotation(id, p, r);
    put(Vec3(p), v);
    put(r, v + 3);
    put(bi.GetLinearVelocity(id), v + 7);
    put(bi.GetAngularVelocity(id), v + 10);
    const uint32_t raw = id.GetIndexAndSequenceNumber();
    mix(&raw, sizeof(raw));
    mix(v, sizeof(v));
  }
  for (auto &entry : g_world->characters) {
    float v[3];
    put(Vec3(entry.second.character->GetPosition()), v);
    mix(v, sizeof(v));
  }
  return h;
}

Physics_Stats physics_stats(void) {
  std::lock_guard<std::mutex> guard(g_lock);
  Physics_Stats stats = {0, 0, 0, 0.0f};
  if (!g_world) return stats;
  stats.bodies = (int)g_world->system.GetNumBodies();
  stats.active_bodies = (int)g_world->system.GetNumActiveBodies(EBodyType::RigidBody);
  stats.characters = (int)g_world->characters.size();
  stats.last_step_ms = g_world->last_step_ms;
  return stats;
}

}  // extern "C"

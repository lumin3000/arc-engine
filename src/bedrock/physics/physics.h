#ifndef ARC_PHYSICS_H
#define ARC_PHYSICS_H

#include <stdbool.h>
#include <stdint.h>

// physics module: rigid bodies, a character controller and ray casts on top of
// Jolt. One world per process. Time advances only in whole fixed steps of
// PHYSICS_STEP_SECONDS, so a run that feeds the same calls in the same order
// gives the same result. Every function may be called from any thread; calls
// are serialised inside.
//
// World space is right-handed with y up, lengths in metres. Quaternions are
// x y z w. A body or character id of 0 means "none".

#ifdef __cplusplus
extern "C" {
#endif

#define PHYSICS_STEP_SECONDS (1.0f / 60.0f)

void physics_init(void);      // creates the empty world
void physics_shutdown(void);
void physics_reset(void);     // removes every body and character and restarts the step count

void physics_set_gravity(float x, float y, float z);

// Boxes. A fixed box never moves; a moving one is simulated with the given density (kg/m^3, <= 0 for 1000).
uint32_t physics_add_box(const float pos[3], const float quat[4], const float half[3], bool moving, float density);
void physics_remove_body(uint32_t body);
void physics_set_transform(uint32_t body, const float pos[3], const float quat[4]);
bool physics_get_transform(uint32_t body, float pos[3], float quat[4]);
void physics_set_velocity(uint32_t body, const float linear[3]);
void physics_add_impulse(uint32_t body, const float impulse[3]);
bool physics_is_active(uint32_t body);
// Position and rotation of `count` bodies into out[7 * count] (zeros for ids that do not exist).
void physics_get_transforms(const uint32_t *bodies, int count, float *out);

// Character: an upright capsule that walks on bodies and pushes moving ones. pos is the point under its feet.
uint32_t physics_add_character(const float feet[3], float radius, float height);
void physics_remove_character(uint32_t character);
// Wanted horizontal velocity (m/s) from the next step on; jump_speed > 0 jumps once if it stands on something.
void physics_character_move(uint32_t character, float vx, float vz, float jump_speed);
bool physics_character_state(uint32_t character, float feet[3], bool *on_ground);
// The bodies the character touched in the last step, sensors included. Returns how many were
// written to bodies (at most max).
int physics_character_contacts(uint32_t character, uint32_t *bodies, int max);
// A sensor body is touched but not collided with: characters and bodies pass through it.
void physics_set_sensor(uint32_t body, bool sensor);
void physics_character_teleport(uint32_t character, const float feet[3]);
// Velocity of the character, and putting it somewhere with a given velocity (what a client does
// with the state a server sends it). Its contact with the ground is worked out anew.
bool physics_character_velocity(uint32_t character, float velocity[3]);
void physics_character_set(uint32_t character, const float feet[3], const float velocity[3]);

// Adds `seconds` to the clock and runs every whole fixed step that has become due (at most
// max_steps; the rest of the backlog is dropped). Returns the number of steps run.
int physics_update(float seconds, int max_steps);
uint64_t physics_step_count(void);

typedef struct {
    uint32_t body;
    float distance;
    float point[3];
    float normal[3];
} Physics_Ray_Hit;
// dir need not be normalised. Returns false when nothing is hit within max_distance.
bool physics_raycast(const float origin[3], const float dir[3], float max_distance, Physics_Ray_Hit *hit);

// A hash of every body's position, rotation and velocity, for comparing two runs.
uint64_t physics_state_hash(void);

typedef struct {
    int bodies;
    int active_bodies;
    int characters;
    float last_step_ms;  // wall time of the most recent fixed step
} Physics_Stats;
Physics_Stats physics_stats(void);

#ifdef __cplusplus
}
#endif

#endif

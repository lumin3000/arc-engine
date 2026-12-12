#ifndef ARC_SCENE3D_H
#define ARC_SCENE3D_H

#include <stdbool.h>

// scene3d module: boxes in free 3D space under a perspective camera, with
// depth, back-face culling, one directional light with one shadow map, and
// frustum culling. It shares only the gfx module's device with the other
// render paths and draws from two of the consumer's frame hooks:
//
//   .on_pre_pass_render  = scene3d_prepare   // cull, upload, shadow pass
//   .on_post_mesh_render = scene3d_draw      // lit pass inside the swapchain pass
//
// World space is right-handed with y up. The setters may be called from any
// thread; what they set is used from the next prepared frame on.

#define SCENE3D_MAX_BOXES 131072

typedef struct {
    float pos[3];    // centre
    float half[3];   // half extents along the box's own axes
    float quat[4];   // rotation, x y z w; all zero counts as no rotation
    float color[4];  // rgba, linear
} Scene3D_Box;

typedef struct {
    int boxes;          // boxes in the scene
    int drawn;          // boxes inside the camera frustum last frame
    int shadow_casters; // boxes inside the shadow volume last frame
    float prepare_ms;   // CPU time of the last scene3d_prepare
} Scene3D_Stats;

void scene3d_init(void);      // once, with the graphics device up
void scene3d_shutdown(void);

void scene3d_set_camera(const float eye[3], const float target[3], float fov_y_degrees, float near_z, float far_z);
// dir points from the scene towards the sun. ambient is added to every surface.
void scene3d_set_sun(const float dir[3], const float color[3], float ambient);
// Shadows cover a square of this half size around the camera target; 0 turns them off.
void scene3d_set_shadow_range(float half_size);
// Replaces the scene with a copy of boxes[0..count). count above SCENE3D_MAX_BOXES is refused.
bool scene3d_set_boxes(const Scene3D_Box *boxes, int count);

void scene3d_prepare(void);
void scene3d_draw(void);

Scene3D_Stats scene3d_stats(void);

#endif

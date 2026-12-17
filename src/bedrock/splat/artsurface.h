// Immutable triangle lists baked on workers and uploaded on the render thread.
#pragma once
#include <stddef.h>
#include "splat.h"
// Surface kinds the engine draws itself (material[0]); the others belong to splat_user.glsl.
// A face cut to the alpha of its atlas tile: UV in dark.rg, tile number in dark.b.
#define ARTSURFACE_CUTOUT 14
// Plain painted triangles with an authored model-space normal in dark.rgb (128 + 127*n).
#define ARTSURFACE_SMOOTH 15
typedef struct {
    float position[3];
    uint8_t tones[4][4]; // dark, base, light, accent (RGBA)
    uint8_t material[4]; // surface kind, then three bytes for splat_user.glsl
} ArtSurfaceVertex;
typedef struct ArtSurface ArtSurface;
void artsurface_atlas(const uint8_t *rgba, int size);
ArtSurface *artsurface_create(const ArtSurfaceVertex *vertices, int count);
void artsurface_pose(ArtSurface *surface, float x, float z, float heading, bool shown);
// Translates the visible mesh and its shadow caster together.
void artsurface_pose3(ArtSurface *surface, float x, float y, float z, float heading, bool shown);
void artsurface_destroy(ArtSurface *surface);
bool artsurface_visible(void);
size_t artsurface_bytes(void);
// The cut-outs of the look for the draws that follow: an fs_cutout_params of splat.glsl.
void artsurface_cutouts(const void *params, size_t size);
void artsurface_draw(const Splat_Mat4 *view, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr, Splat_Vec4 tint);
// Whether the object codes the consumer's splat_user_surface_object hook returns are written into
// the colour alpha of the post pipeline. Default off: every pixel keeps alpha 1, which the ink
// pass reads as unassigned.
void artsurface_object_codes(bool enabled);
// The same geometry into a shadow map: caster depth only.
void artsurface_cast(const Splat_Mat4 *view, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr, bool dynamic, Splat_Vec4 bounds);

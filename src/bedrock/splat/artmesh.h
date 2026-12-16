// Opaque triangles composited in the pixel-art targets. Render-thread API.
// A batch owns immutable geometry and a replaceable stream of affine instances.
#pragma once
#include "splat.h"
#include "../../../external/sokol/c/sokol_gfx.h"
typedef struct Artmesh_Batch Artmesh_Batch;
typedef struct {
    float position[3];
    // RGB; alpha is the tag: 0 top swatch, 1 lit swatch, 2 shade swatch, 3..247 shade swatch with
    // material class tag - 1, 248..254 read by splat_user.glsl, 255 shade swatch, emissive
    uint8_t color[4];
} Artmesh_Vertex;
typedef struct {
    float transform[3][4]; // affine rows
    // Where the vertex stage of splat_user.glsl makes a vertex sample the albedo, row 1 supplies
    // the alternate value tint (RGB); A=255 uses the original RGB texture, A=0 its painted value channel.
    // swatch[0] alpha: object code for a consumer's look, 0..126; 255 = none
    uint8_t swatch[3][4]; // RGB multipliers for authored vertex colour
} Artmesh_Instance;
Artmesh_Batch *artmesh_create(const Artmesh_Vertex *vertices, int count);
Artmesh_Batch *artmesh_create_box(void); // centred unit cube with three face swatches
// Optional shared albedo, sampled by the vertices splat_user.glsl gives a UV.
void artmesh_albedo(const uint8_t *rgba, int width, int height);
void artmesh_instances(Artmesh_Batch *batch, const Artmesh_Instance *rows, int count);
void artmesh_destroy(Artmesh_Batch *batch);
bool artmesh_visible(void);
void artmesh_draw(const Splat_Mat4 *view, Splat_Vec4 cam, Splat_Vec4 dep,
                  Splat_Vec4 zr, Splat_Vec4 tint);
// Whether instance object codes (swatch[0] alpha) are written into the colour alpha of the post
// pipeline. Default off: every pixel keeps alpha 1, which the ink pass reads as unassigned.
void artmesh_object_codes(bool enabled);
// The cut-outs of the look for the draws that follow (art meshes and art surfaces of the post
// pipeline): the rows and vectors of fs_cutout_params in splat.glsl.
void artmesh_cutouts(const float at[8][4], const float shape[4], const float dither[4], float floor);
// The same geometry into a shadow map: caster depth only.
void artmesh_cast(const Splat_Mat4 *view, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr, bool dynamic, Splat_Vec4 bounds);

// A picture of art meshes on their own, outside the world: drawn into a colour image of the
// caller's with the plain art mesh program (the one the world uses when the lighting pass is
// off). Render thread; artmesh_picture_draw runs outside any pass.
typedef struct Artmesh_Picture Artmesh_Picture;
// `colour` stays the caller's: an RGBA8 image of this size usable as a colour attachment, one
// sample a pixel. The picture adds the depth it needs.
Artmesh_Picture *artmesh_picture_create(sg_image colour, int width, int height);
// The albedo for vertices splat_user.glsl gives a UV (RGBA, copied); white until it is set.
void artmesh_picture_albedo(Artmesh_Picture *picture, const uint8_t *rgba, int width, int height);
// Replaces what the picture shows: one triangle list in `parts` consecutive runs, run i being
// counts[i] vertices (0 = none) drawn with instances[i].
void artmesh_picture_meshes(Artmesh_Picture *picture, const Artmesh_Vertex *vertices, const int *counts,
                            const Artmesh_Instance *instances, int parts);
// Clears the image to transparent and draws the meshes under this camera (as artmesh_draw).
void artmesh_picture_draw(Artmesh_Picture *picture, const Splat_Mat4 *view, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr);
void artmesh_picture_destroy(Artmesh_Picture *picture);

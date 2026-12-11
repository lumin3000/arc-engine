// Opaque triangles composited in the pixel-art targets. Render-thread API.
// A batch owns immutable geometry and a replaceable stream of affine instances.
#pragma once
#include "splat.h"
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
// The same geometry into a shadow map: caster depth only.
void artmesh_cast(const Splat_Mat4 *view, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr, bool dynamic, Splat_Vec4 bounds);

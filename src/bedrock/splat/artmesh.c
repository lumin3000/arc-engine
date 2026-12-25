#include "bedrock/engine_host.h"
#include "artmesh.h"
#include "artsurface.h"
#include "../../../external/sokol/c/sokol_gfx.h"
#include "../../log.h"
#include "splat_shader.h"
#include <stdlib.h>
#include <string.h>

struct Artmesh_Batch {
    sg_buffer geometry, instances;
    Artmesh_Instance *rows; // as last uploaded
    int vertices, count, capacity;
    struct Artmesh_Batch *next;
};
static Artmesh_Batch *batches;
static int visible_batches;
static bool object_codes;
void artmesh_object_codes(bool enabled) { object_codes = enabled; splat_picture_changed(); }
static sg_shader shader;
static sg_pipeline pipeline, cast_pipeline;
static fs_cutout_params_t cutouts;
void artmesh_cutouts(const float at[8][4], const float shape[4], const float dither[4], float floor) {
    memcpy(cutouts.cutout_at, at, sizeof cutouts.cutout_at);
    memcpy(&cutouts.cutout_shape, shape, sizeof cutouts.cutout_shape);
    memcpy(&cutouts.cutout_dither, dither, sizeof cutouts.cutout_dither);
    cutouts.cutout_floor = (Splat_Vec4){{floor, 0, 0, 0}};
    artsurface_cutouts(&cutouts, sizeof cutouts);
}
static sg_image albedo;
static sg_view albedo_view;
static sg_sampler albedo_sampler;
void artmesh_albedo(const uint8_t *rgba, int width, int height) {
    splat_picture_changed();
    if (albedo_view.id) sg_destroy_view(albedo_view);
    if (albedo.id) sg_destroy_image(albedo);
    albedo = sg_make_image(&(sg_image_desc){.width=width,.height=height,.pixel_format=SG_PIXELFORMAT_RGBA8,
        .data.mip_levels[0]={rgba,(size_t)width*height*4},.label="artmesh-albedo"});
    albedo_view = sg_make_view(&(sg_view_desc){.texture.image=albedo});
    if (!albedo_sampler.id) albedo_sampler=sg_make_sampler(&(sg_sampler_desc){
        .min_filter=SG_FILTER_LINEAR,.mag_filter=SG_FILTER_LINEAR,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
}

static void fail(const char *reason) {
    LOG_ERROR("[artmesh] %s\n", reason);
    exit(1);
}
static sg_vertex_layout_state vertex_layout(void) {
    return (sg_vertex_layout_state){
        .buffers = {{.stride = sizeof(Artmesh_Vertex)},
                    {.stride = sizeof(Artmesh_Instance), .step_func = SG_VERTEXSTEP_PER_INSTANCE}},
        .attrs = {
            [ATTR_artmesh_position] = {.format = SG_VERTEXFORMAT_FLOAT3},
            [ATTR_artmesh_color] = {.format = SG_VERTEXFORMAT_UBYTE4N},
            [ATTR_artmesh_row0] = {.buffer_index = 1, .format = SG_VERTEXFORMAT_FLOAT4},
            [ATTR_artmesh_row1] = {.buffer_index = 1, .format = SG_VERTEXFORMAT_FLOAT4},
            [ATTR_artmesh_row2] = {.buffer_index = 1, .format = SG_VERTEXFORMAT_FLOAT4},
            [ATTR_artmesh_top] = {.buffer_index = 1, .format = SG_VERTEXFORMAT_UBYTE4N},
            [ATTR_artmesh_lit] = {.buffer_index = 1, .format = SG_VERTEXFORMAT_UBYTE4N},
            [ATTR_artmesh_shade] = {.buffer_index = 1, .format = SG_VERTEXFORMAT_UBYTE4N},
        }};
}
static void make_pipeline(void) {
    if (!albedo.id) { const uint8_t white[4]={255,255,255,255}; artmesh_albedo(white,1,1); }
    shader = sg_make_shader(splat_post_enabled() ? artmesh_post_shader_desc(engine_shader_backend()) : artmesh_shader_desc(engine_shader_backend()));
    sg_pipeline_desc desc = {
        .shader = shader,
        .layout = vertex_layout(),
        .depth = {.pixel_format = SG_PIXELFORMAT_DEPTH, .compare = SG_COMPAREFUNC_LESS_EQUAL, .write_enabled = true},
        .color_count = splat_post_enabled() ? 4 : 2, .colors = {{.pixel_format = SG_PIXELFORMAT_RGBA8},{.pixel_format = SG_PIXELFORMAT_RGBA8},{.pixel_format=SG_PIXELFORMAT_RGBA8},{.pixel_format=SG_PIXELFORMAT_RGBA16F}},
        .sample_count = 1, .label = "artmesh-pipeline",
    };
    pipeline = sg_make_pipeline(&desc);
    if (sg_query_pipeline_state(pipeline) != SG_RESOURCESTATE_VALID) fail("pipeline creation failed");
    if (!splat_post_enabled()) return;
    desc.shader = sg_make_shader(artmesh_cast_shader_desc(engine_shader_backend()));
    desc.color_count = 1;
    desc.colors[0].pixel_format = SG_PIXELFORMAT_R16F;
    desc.label = "artmesh-cast-pipeline";
    cast_pipeline = sg_make_pipeline(&desc);
    if (sg_query_pipeline_state(cast_pipeline) != SG_RESOURCESTATE_VALID) fail("cast pipeline creation failed");
}
Artmesh_Batch *artmesh_create(const Artmesh_Vertex *vertices, int count) {
    if (!vertices || count <= 0 || count % 3) fail("expected a triangle list");
    if (!batches) make_pipeline();
    Artmesh_Batch *b = calloc(1, sizeof *b);
    if (!b) fail("out of memory");
    b->geometry = sg_make_buffer(&(sg_buffer_desc){
        .data = {vertices, (size_t)count * sizeof *vertices}, .label = "artmesh-triangles"});
    if (sg_query_buffer_state(b->geometry) != SG_RESOURCESTATE_VALID) fail("geometry upload failed");
    b->vertices = count;
    b->next = batches;
    batches = b;
    return b;
}
Artmesh_Batch *artmesh_create_box(void) {
    Artmesh_Vertex vertices[36];
    const int corners[6] = {0, 1, 3, 0, 3, 2};
    for (int face = 0; face < 6; face++) {
        const int axis = face / 2;
        const uint8_t swatch = face == 3 ? 0 : face == 0 || face == 5 ? 1 : 2;
        for (int i = 0; i < 6; i++) {
            Artmesh_Vertex *v = &vertices[face * 6 + i];
            v->position[axis] = (face & 1) - 0.5f;
            v->position[(axis + 1) % 3] = (corners[i] & 1) - 0.5f;
            v->position[(axis + 2) % 3] = (corners[i] >> 1) - 0.5f;
            v->color[0] = v->color[1] = v->color[2] = 255;
            v->color[3] = swatch;
        }
    }
    return artmesh_create(vertices, 36);
}
void artmesh_instances(Artmesh_Batch *b, const Artmesh_Instance *rows, int count) {
    if (count < 0 || (count && !rows)) fail("invalid instance stream");
    for (int i = 0; i < count; i++) {
        const uint8_t code = rows[i].swatch[0][3];
        if (code != 255 && code > 126) fail("instance object code outside 0..126");
    }
    if (count == b->count && (!count || !memcmp(b->rows, rows, (size_t)count * sizeof *rows))) return;
    splat_picture_changed();
    if (count > b->capacity) {
        if (b->instances.id) sg_destroy_buffer(b->instances);
        b->capacity = count;
        b->rows = realloc(b->rows, (size_t)count * sizeof *rows);
        if (!b->rows) fail("out of memory");
        b->instances = sg_make_buffer(&(sg_buffer_desc){
            .size = (size_t)count * sizeof *rows, .usage.stream_update = true, .label = "artmesh-transforms"});
        if (sg_query_buffer_state(b->instances) != SG_RESOURCESTATE_VALID) fail("instance allocation failed");
    }
    if (count) {
        memcpy(b->rows, rows, (size_t)count * sizeof *rows);
        sg_update_buffer(b->instances, &(sg_range){rows, (size_t)count * sizeof *rows});
    }
    visible_batches += (count > 0) - (b->count > 0);
    b->count = count;
}
void artmesh_destroy(Artmesh_Batch *b) {
    Artmesh_Batch **link = &batches;
    while (*link && *link != b) link = &(*link)->next;
    if (!*link) fail("unknown geometry");
    *link = b->next;
    sg_destroy_buffer(b->geometry);
    if (b->instances.id) sg_destroy_buffer(b->instances);
    visible_batches -= b->count > 0;
    if (b->count) splat_picture_changed();
    free(b->rows);
    free(b);
    if (!batches) {
        sg_destroy_pipeline(pipeline); sg_destroy_shader(shader);
        if (cast_pipeline.id) {
            sg_destroy_shader(sg_query_pipeline_desc(cast_pipeline).shader);
            sg_destroy_pipeline(cast_pipeline);
            cast_pipeline = (sg_pipeline){0};
        }
    }
}
bool artmesh_visible(void) { return visible_batches > 0 || artsurface_visible(); }
void artmesh_draw(const Splat_Mat4 *view, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr, Splat_Vec4 tint) {
    artsurface_draw(view,cam,dep,zr,tint);
    if (!visible_batches) return;
    const vs_artmesh_params_t p = {.view = *view, .cam = cam, .dep = dep, .zr = zr, .backdrop = tint,
        .object = {{object_codes ? 1.0f : 0.0f, 0, 0, 0}}};
    sg_apply_pipeline(pipeline);
    sg_apply_uniforms(UB_vs_artmesh_params, &SG_RANGE(p));
    if (splat_post_enabled()) sg_apply_uniforms(UB_fs_cutout_params, &SG_RANGE(cutouts));
    for (Artmesh_Batch *b = batches; b; b = b->next) {
        if (!b->count) continue;
        sg_apply_bindings(&(sg_bindings){.vertex_buffers = {b->geometry, b->instances}, .views[VIEW_mesh_albedo]=albedo_view, .samplers[SMP_mesh_sampler]=albedo_sampler});
        sg_draw(0, b->vertices, b->count);
    }
}
void artmesh_cast(const Splat_Mat4 *view, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr, bool dynamic, Splat_Vec4 bounds) {
    artsurface_cast(view,cam,dep,zr,dynamic,bounds);
    if (!dynamic || !visible_batches) return;
    const vs_artmesh_params_t p = {.view = *view, .cam = cam, .dep = dep, .zr = zr};
    sg_apply_pipeline(cast_pipeline);
    sg_apply_uniforms(UB_vs_artmesh_params, &SG_RANGE(p));
    for (Artmesh_Batch *b = batches; b; b = b->next) {
        if (!b->count) continue;
        sg_apply_bindings(&(sg_bindings){.vertex_buffers = {b->geometry, b->instances}});
        sg_draw(0, b->vertices, b->count);
    }
}

#define PICTURE_MAX_PARTS 16
struct Artmesh_Picture {
    sg_image depth_colour, depth, albedo;
    sg_view albedo_view;
    sg_attachments attachments;
    sg_buffer vertices, instances;
    int counts[PICTURE_MAX_PARTS], parts;
};
static sg_shader picture_shader;
static sg_pipeline picture_pipeline;
static sg_sampler picture_sampler;
static int pictures;
Artmesh_Picture *artmesh_picture_create(sg_image colour, int width, int height) {
    if (width <= 0 || height <= 0) fail("picture: invalid size");
    Artmesh_Picture *p = calloc(1, sizeof *p);
    if (!p) fail("out of memory");
    if (!pictures++) {
        picture_shader = sg_make_shader(artmesh_shader_desc(engine_shader_backend()));
        picture_pipeline = sg_make_pipeline(&(sg_pipeline_desc){
            .shader = picture_shader, .layout = vertex_layout(), .sample_count = 1, .color_count = 2,
            .colors = {{.pixel_format = SG_PIXELFORMAT_RGBA8}, {.pixel_format = SG_PIXELFORMAT_RGBA8}},
            .depth = {.pixel_format = SG_PIXELFORMAT_DEPTH, .compare = SG_COMPAREFUNC_LESS_EQUAL, .write_enabled = true},
            .label = "artmesh-picture-pipeline"});
        if (sg_query_pipeline_state(picture_pipeline) != SG_RESOURCESTATE_VALID) fail("picture pipeline creation failed");
        picture_sampler = sg_make_sampler(&(sg_sampler_desc){.min_filter = SG_FILTER_LINEAR, .mag_filter = SG_FILTER_LINEAR,
            .wrap_u = SG_WRAP_CLAMP_TO_EDGE, .wrap_v = SG_WRAP_CLAMP_TO_EDGE});
    }
    sg_image_desc desc = {.width = width, .height = height, .sample_count = 1,
        .usage.color_attachment = true, .pixel_format = SG_PIXELFORMAT_RGBA8};
    p->depth_colour = sg_make_image(&desc); // the program's second output
    desc.usage.color_attachment = false;
    desc.usage.depth_stencil_attachment = true;
    desc.pixel_format = SG_PIXELFORMAT_DEPTH;
    p->depth = sg_make_image(&desc);
    p->attachments.colors[0] = sg_make_view(&(sg_view_desc){.color_attachment.image = colour});
    p->attachments.colors[1] = sg_make_view(&(sg_view_desc){.color_attachment.image = p->depth_colour});
    p->attachments.depth_stencil = sg_make_view(&(sg_view_desc){.depth_stencil_attachment.image = p->depth});
    const uint8_t white[4] = {255, 255, 255, 255};
    artmesh_picture_albedo(p, white, 1, 1);
    return p;
}
void artmesh_picture_albedo(Artmesh_Picture *p, const uint8_t *rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) fail("picture: invalid albedo");
    if (p->albedo.id) { sg_destroy_view(p->albedo_view); sg_destroy_image(p->albedo); }
    p->albedo = sg_make_image(&(sg_image_desc){.width = width, .height = height, .pixel_format = SG_PIXELFORMAT_RGBA8,
        .data.mip_levels[0] = {rgba, (size_t)width * height * 4}});
    p->albedo_view = sg_make_view(&(sg_view_desc){.texture.image = p->albedo});
}
void artmesh_picture_meshes(Artmesh_Picture *p, const Artmesh_Vertex *vertices, const int *counts,
                            const Artmesh_Instance *instances, int parts) {
    if (!vertices || !counts || !instances || parts < 1 || parts > PICTURE_MAX_PARTS) fail("picture: invalid meshes");
    int total = 0;
    for (int i = 0; i < parts; i++) {
        if (counts[i] < 0 || counts[i] % 3) fail("picture: expected triangle lists");
        total += counts[i];
    }
    if (!total) fail("picture: no triangles");
    if (p->vertices.id) { sg_destroy_buffer(p->vertices); sg_destroy_buffer(p->instances); }
    p->vertices = sg_make_buffer(&(sg_buffer_desc){.data = {vertices, (size_t)total * sizeof *vertices}});
    p->instances = sg_make_buffer(&(sg_buffer_desc){.data = {instances, (size_t)parts * sizeof *instances}});
    if (sg_query_buffer_state(p->vertices) != SG_RESOURCESTATE_VALID || sg_query_buffer_state(p->instances) != SG_RESOURCESTATE_VALID)
        fail("picture: geometry upload failed");
    memcpy(p->counts, counts, (size_t)parts * sizeof *counts);
    p->parts = parts;
}
void artmesh_picture_draw(Artmesh_Picture *p, const Splat_Mat4 *view, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr) {
    if (!p->parts) fail("picture: drawn before its meshes were set");
    const vs_artmesh_params_t params = {.view = *view, .cam = cam, .dep = dep, .zr = zr};
    sg_begin_pass(&(sg_pass){.attachments = p->attachments,
        .action = {.colors = {{.load_action = SG_LOADACTION_CLEAR, .clear_value = {0, 0, 0, 0}},
                              {.load_action = SG_LOADACTION_DONTCARE, .store_action = SG_STOREACTION_DONTCARE}},
                   .depth = {.load_action = SG_LOADACTION_CLEAR, .clear_value = 1}},
        .label = "artmesh-picture"});
    sg_apply_pipeline(picture_pipeline);
    sg_apply_uniforms(UB_vs_artmesh_params, &SG_RANGE(params));
    int start = 0;
    for (int i = 0; i < p->parts; i++) {
        if (!p->counts[i]) continue;
        sg_apply_bindings(&(sg_bindings){.vertex_buffers = {p->vertices, p->instances},
            .vertex_buffer_offsets[1] = i * (int)sizeof(Artmesh_Instance),
            .views[VIEW_mesh_albedo] = p->albedo_view, .samplers[SMP_mesh_sampler] = picture_sampler});
        sg_draw(start, p->counts[i], 1);
        start += p->counts[i];
    }
    sg_end_pass();
}
void artmesh_picture_destroy(Artmesh_Picture *p) {
    if (p->vertices.id) { sg_destroy_buffer(p->vertices); sg_destroy_buffer(p->instances); }
    sg_destroy_view(p->albedo_view);
    sg_destroy_image(p->albedo);
    for (int i = 0; i < 2; i++) sg_destroy_view(p->attachments.colors[i]);
    sg_destroy_view(p->attachments.depth_stencil);
    sg_destroy_image(p->depth_colour);
    sg_destroy_image(p->depth);
    free(p);
    if (!--pictures) {
        sg_destroy_pipeline(picture_pipeline);
        sg_destroy_shader(picture_shader);
        sg_destroy_sampler(picture_sampler);
    }
}


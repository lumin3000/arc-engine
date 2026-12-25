// Portions follow ink-studio by siliconjungle (MIT, Copyright (c) 2026 siliconjungle; full
// notice in LICENSE.ink-studio next to this file): the splat data layout, the orthographic
// projection and falloff of cli/render.js.
// splat.h — Gaussian splat clouds: loading (.splat v1), GPU upload, offscreen
// rendering into an art-pixel grid with a palette resolve, and compositing.
//
// Frame wiring (consumer side):
//   on_render_ready     -> splat_init()
//   on_pre_pass_render  -> splat_render_offscreen()   (outside any pass)
//   on_post_mesh_render -> splat_composite(...)       (inside the swapchain pass)
//
// The view is orthographic and fixed in direction; splats are uploaded in
// back-to-front order for that direction once (splat_upload).

#ifndef ARC_SPLAT_H
#define ARC_SPLAT_H

#include <stdbool.h>
#include <stdint.h>

typedef struct { float v[16]; } Splat_Mat4;
typedef struct { float v[4]; } Splat_Vec4;

#define SPLAT_FLOATS 16
// A filled axis-aligned rectangular patch in the same instance stream. The three
// diagonal slots hold squared half-extents (one zero); RGB, position and skinning are shared.
#define SPLAT_FLAT_PATCH (-4.0f)
// Density-four Gaussian anchored to a horizontal surface, with depth across its footprint.
#define SPLAT_GROUND_DAB (-5.0f)
#define SPLAT_MAX_PALETTE 64

typedef struct Splat_Cloud {
    uint32_t count;
    uint32_t pal_n;
    uint32_t bone_n;
    uint32_t frame_n;
    float fps;
    float radius;
    float bmin[3], bmax[3];
    bool has_cam;
    // yaw, pitch, dist, target xyz, eyeD, oh, focal, near, px, dither, W, H, has authored figure pitch, authored pitch (rad)
    float cam[16];
    float cam_view[16];
    uint32_t pal[SPLAT_MAX_PALETTE];
    float *data;   // count * SPLAT_FLOATS
    float *bones;  // frame_n * bone_n * 12, or NULL
} Splat_Cloud;

typedef struct Splat_View {
    float view[16];     // world -> view, column-major
    float ortho_half_h; // world units
    float eye_dist;     // distance of the eye from the target
    float radius;       // depth normalisation radius
    float near_dist;
    int art_w, art_h;   // art grid; samples target is 2x
    // The sun's place in its day (0 and 1 midnight, 0.5 noon), how far the lit picture is pulled
    // towards sky_tint at night (0..1), and that colour.
    float sky_phase, night, sky_tint[3];
    float user[2];      // the consumer's, handed to splat_user.glsl as they are (scene.xy)
    float dither;
    float outline;      // 0 = reference look; 1 = dark contour on silhouettes and depth steps
    float outline_step; // world depth step that draws a contour when outline is on
    int phase_x, phase_y; // ordered-dither phase of art pixel (0,0), so the pattern stays on the world
    int scale;          // composite scale in physical px per art px; 0 = largest integer fit
    bool footprint;     // integrate translucent opacity at four quarter-pixel offsets
    float soft_min_sigma, soft_max_sigma; // projected short-axis sigma in art pixels, 0 = unbounded
    bool soft;          // use Gaussian opacity for solid points (Ink soft option)
    int static_cut;     // 1 = draw the static cloud with the opaque cut too (diagnostics)
    int lod_force;      // chunk worlds: -1 = pick the level from the art-pixel size, else that level
    int transparent;    // 1 = art pixels with no splat are transparent, so the composite lies over the host's frame
    int offset_px[2];   // composite offset in physical pixels (x right, y down), e.g. to undo art-pixel snapping
    float lamp_seconds, lamp_height; // local light animation clock and emitter elevation
    bool disable_sun_shadows; // keep directional and local lighting when cast shadows are off
    bool plain_finish;  // leave out the optional finish of Splat_Post for this frame
    bool bypass_palette; // keep continuous RGB instead of resolving against the 64-colour world palette
} Splat_View;

typedef enum {
    SPLAT_SHOW_ART = 0,
    SPLAT_SHOW_NATIVE = 1,
    SPLAT_SHOW_SAMPLES = 2,
    // the native picture with its colours exactly as the resolve reads them, covering whatever is
    // behind (the plain one is laid over it by the target's alpha): for reading the target back
    // from a screenshot
    SPLAT_SHOW_NATIVE_RAW = 3,
    // diagnostics: the art grid's hardware depth, grey by distance from the eye (near is light)
    // with a dark contour every half world unit; dark red where nothing was drawn
    SPLAT_SHOW_DEPTH = 4,
    SPLAT_SHOW_NORMALIZED_DEPTH,
    SPLAT_SHOW_GEOMETRY,
    SPLAT_SHOW_MATERIAL,
    // Lossless diagnostics: each adjacent pair of physical pixels carries four source bytes.
    SPLAT_SHOW_DEPTH_BITS,
    SPLAT_SHOW_NORMALIZED_BITS,
    SPLAT_SHOW_GEOMETRY_BITS,
    SPLAT_SHOW_MATERIAL_BITS,
} Splat_Show;

typedef struct Splat_Stats {
    uint32_t splats;
    uint32_t translucent_drawn;
    bool translucent_active;
    uint32_t skinned_splats;  // drawn per frame (instances x model splats)
    int skin_instances;
    int chunks, chunks_drawn;       // static chunks in the world / drawn last frame
    uint64_t splats_drawn;          // static splats submitted last frame (per pass)
    int skin_drawn;                 // skinned instances drawn last frame
    int lod_level;                  // chunk level drawn last frame (last pass)
    int art_w, art_h;
    int scale;          // composite scale (physical px per target px)
    // per pass ([0] the 2x sample grid, [1] the art grid): static level drawn, static and skinned splats submitted
    int pass_lod[2];
    uint64_t pass_splats[2];
    uint64_t pass_skinned[2];
    uint64_t lod_splats[6];   // static splats held per level (all chunks)
    // GPU memory held: static buffers (every level), skinned model buffers, render targets with the bone texture
    uint64_t static_bytes, skin_bytes, target_bytes;
    uint64_t shadow_redraws, shadow_dynamic_frames;
    int static_shadow_side, dynamic_shadow_side;
    // blended instances last frame: drawn, sorted again (with their splats and the CPU time of
    // sorting and handing the rows over), and the bytes their sorted buffers hold
    int blended_drawn, blended_sorted;
    uint64_t blended_sorted_splats, blended_bytes;
    double blended_sort_ms;
} Splat_Stats;

Splat_Cloud *splat_cloud_load(const char *path);
void splat_cloud_free(Splat_Cloud *c);
// A coarser copy of a cloud, for when it is drawn small: the splats that share a cubic cell of
// side `cell` (in a skinned cloud: and the same first bone) become one splat with their mean
// place, their spread and their average colour; a merged splat of a skinned cloud follows that
// one bone. Palette, bones, frames and camera are copied. The caller frees it.
Splat_Cloud *splat_cloud_merged(const Splat_Cloud *c, float cell);

// A slab from a top-down image (RGBA, rows top down; image up = +z, right = +x): every `step`-th
// opaque pixel becomes an upward dab at height `thickness`, and pixels on the silhouette's edge
// add a darker rim down to y = 0. Centred on the origin, world_per_px per image pixel, static
// (kind 0). NULL if no pixel is opaque.
Splat_Cloud *splat_cloud_from_icon(const uint8_t *rgba, int img_w, int img_h, int step, float world_per_px,
                                   float thickness, int alpha_cut, const uint32_t *pal, int pal_n);

// A solid from a triangle mesh (positions and normals 3 floats per vertex, rgb 3 bytes per vertex,
// 16-bit indices): every triangle is covered with flat dabs about `spacing` apart, facing the
// triangle's normal, coloured by the vertex colours times a fixed directional shade
// (ambient + (1 - ambient) * max(0, n . light), light normalised by the caller). Triangles
// facing straight down are left out. Coordinates are taken as they are (y up), static (kind 0).
// NULL if the mesh yields no dab.
Splat_Cloud *splat_cloud_from_mesh(const float *pos, const uint8_t *rgb, int vert_n, const uint16_t *idx, int idx_n,
                                   float spacing, const float light[3], float ambient, const uint32_t *pal, int pal_n);

// A figure from four orthographic views (RGBA, rows top down): views[0] seen from -z, [1] from +x,
// [2] from +z, [3] from -x; in each the image's right is the viewer's right (+x, +z, -x, -z).
// Every `step`-th image row becomes a ring of flat dabs: its x and z radii are the half-widths of
// the opaque run in the -z/+z and the +x/-x views; around the ring the colour blends the two
// views it faces (the side view's share is cos^2 of the angle to the x axis). The figure stands
// at y = 0 on its own axis, faces -z, is world_per_px per image pixel, and is made skinned
// (kind 12) with two bones: 0 below image row split_row, 1 at and above it. Bones and frames are
// the caller's to fill (bone_n = 2, frame_n = 0). NULL if no row has an opaque run.
Splat_Cloud *splat_cloud_from_views(const uint8_t *const views[4], int img_w, int img_h, int step,
                                    float world_per_px, int alpha_cut, int split_row,
                                    const uint32_t *pal, int pal_n);

// Configure once, before splat_init, to keep the baseline two-attachment path intact.
// The last four finish fields are optional: quantize_levels (0 = off, else steps a channel) and its
// ordered dither act on the finished picture; smooth_light (1) blends between ramp stops;
// surface_noise scales lit surfaces by world-space value noise; noise_pixels (0 = fixed world
// scale) is the period of its coarse octave in art pixels.
// user is the consumer's: both values reach splat_user.glsl as they are (grain.z, grain.w).
typedef struct {
    float outline, ridge, bloom, grade, dither, quantize_levels, quantize_dither, smooth_light, surface_noise, noise_pixels;
    float user[2];
} Splat_Post;
void splat_configure_post(Splat_Post settings);
bool splat_post_enabled(void);
// A look: a second finish of the lighting pass, described by data alone. With one set, the art
// grid is lit in a few irradiance steps, inked on silhouettes and creases, held to the ramp of each
// material, then tinted, lit by the local lights and hazed; the 2x samples and the translucent
// layer take no part. Needs splat_configure_post and splat_enable_sun. Every value may change
// from one frame to the next (render thread); colours are sRGB, 0..1.
#define SPLAT_LOOK_RAMPS 64
#define SPLAT_LOOK_STEPS 8
typedef struct Splat_Look {
    float ambient, sky, sun;          // irradiance: constant, by upward normal, direct sun
    float lamp;                       // gain of the local lights, added after the ramp
    float band[5];                    // irradiance steps, ascending: a surface takes the nearest
    float band_floor;                 // the lowest step a surface takes
    float lamp_base, lamp_albedo;     // local light = lamps * (base + albedo share * surface colour)
    float ink_depth;                  // silhouette: world depth step to the pixel behind
    float ink_depth_pixels;           // its floor, in art pixels of world size
    float ink_normal;                 // crease: cosine below which the left or upper neighbour folds away
    float contact;                    // contact shading strength, 0 = off
    float outline_near, outline_far;  // colour factor of a silhouette pixel, close up and far out
    float inner_near, inner_far;      // the same of a crease pixel
    float ink_fade_lo, ink_fade_hi;   // world units an art pixel between which near turns to far
    float ramp_lightness, ramp_chroma; // weights of the nearest-step search (OKLab)
    float shade[3], lit[3];           // colour balance out of the sun and in it
    float tint[3];                    // tint of the whole picture
    float haze[3], haze_amount;       // distance haze, and its amount at full distance
    float haze_near, haze_far;        // where it starts and how far it runs, in view heights behind the target
    float haze_steps;                 // its ordered-dither steps
    float haze_far_min;               // the least it runs, in world units: a close view keeps its depth of haze
    float low[3], low_amount;         // haze below a level, and its largest amount
    float low_level, low_slope, low_step; // the level (world y), steps a world unit below it, amount a step
    float light_dir[3];               // direction towards the direct light; all zero = the sun of the day
    float skew[3];                    // irradiance added by where the normal points (its dot with this)
    // Light wells: bands of direct light across the world, every well_period units of
    // dot(position, well_dir) + well_offset. well_period 0 = none, the direct light is whole.
    float well_dir[3], well_offset, well_period;
    float well_shaft_lo, well_shaft_hi; // distance from a band's middle between which its direct light fades out
    float well_lit_base, well_lit_gain; // direct light = base + gain * band
    float well_beam_lo, well_beam_hi;   // the same distances for the tint, applied after the ramp
    float well_slit_at, well_slit_lo, well_slit_hi; // a narrow second band beside each: its distance, and its fade
    float well_slit_gain, well_slit_side; // its strength, and how far along the period it lies
    float well_shade[3];              // tint outside the bands
    float well_glow[3];               // tint inside them
    float well_water;                 // how much of that tint the water takes (0..1)
    // Joints of a slab floor, for materials whose parameters name a slab size (splat_set_look_materials).
    float joint_dark;                 // how much a joint darkens
    float slab_vary;                  // lightness range from slab to slab
    float fleck[3];                   // light added to scattered flecks
    // Water: where nothing stands above sea_level the picture shows a water surface at that level,
    // in the steps of ramp water_ramp (dark to light: deep, shallow, near shore, foam, bank edge).
    // water_ramp < 0 = none. Its shore map (splat_set_look_water) covers the square of water_size
    // world units from (water_x0, water_z0).
    float water_ramp, sea_level, water_x0, water_z0, water_size;
    // Point lights of the look (splat_set_look_lamps), added after the ramp with the gain `lamp`:
    // their two colours, and the height (world y) above which nothing is lit by them.
    float lamp_warm[3], lamp_cool[3], lamp_ceiling;
    // The lamps of the light field (splat_set_lights) under the look. lamp_field_reach 0: added as
    // they are without a look, in their own colours. Above 0: each is a point light of the look
    // instead, at the height lamp_field_height (world y), reaching its radius times
    // lamp_field_reach, warm, or cool where its colour is bluer than red, times its profile's
    // gain, without flicker; it still lights only the cells the field lists it for.
    float lamp_field_reach, lamp_field_height;
    // Drawings (splat_set_look_patterns) on the materials whose parameters name one: a drawing
    // lightens or darkens the surface colour by pattern_gain a step, at pattern_density texels a
    // world unit, fading out between pattern_lod_lo and pattern_lod_hi art pixels a world unit.
    float pattern_gain, pattern_density, pattern_lod_lo, pattern_lod_hi;
    float lone_pixels;                // 1 = a face pixel alone among four alike takes their colour
    float halo;                       // light the emitters shed on the pixels around them
    // Light of the wells scattered in the air under scatter_ceiling (world y; 0 = none), at most
    // scatter_depth world units of it.
    float scatter[3], scatter_ceiling, scatter_depth;
    float ink_object_step, ink_object_pixels; // silhouette between two objects: world depth step, and its floor in art pixels of world size
    float figure_unit;                  // world units an art pixel below which a figure's silhouette takes figure colour
    float figure[3];                    // that colour, sRGB
    // Cut-outs (splat_set_look_cutouts): art meshes and art surfaces nearer the eye than a point
    // kept in view by more than cutout_margin world units, inside an ellipse around that point on
    // the picture, are left out on a 4x4 ordered pattern so the point shows through. cutout_radius
    // is the ellipse's half height in art pixels (0 = no cut-outs) and cutout_aspect its width over
    // its height; cutout_amount is the share of pixels left out in its middle, falling to none at
    // the rim from the squared radius cutout_edge (0..1) outwards. Nothing lower than cutout_floor
    // above a point's floor is cut, nor an art mesh of the object code cutout_keep. Splats and the
    // shadow maps take no part.
    float cutout_radius, cutout_aspect, cutout_margin, cutout_amount, cutout_edge, cutout_floor, cutout_keep;
} Splat_Look;
void splat_set_look(const Splat_Look *look);  // NULL: no look, the picture is finished as before
// The ramps of the look: `ramps` rows of `steps` RGBA8 colours, dark to light (alpha 0 = no such
// step). A surface of material class SPLAT_MATERIAL_RAMP_FIRST + r (splat.glsl) is held to row r;
// other classes keep their lit colour. Copied now; render thread.
void splat_set_look_ramps(const uint8_t *rgba, int ramps, int steps);
// Parameters of the materials of the look, four bytes a ramp row: [0] slab size of its floor joints
// in world units (0 = none); [1] its drawing, 1 + the layer of splat_set_look_patterns (0 = none);
// [2] the side of that drawing in texels; [3] unused, 0. Needs ramps of at most SPLAT_LOOK_STEPS - 1 steps
// (the parameters ride in the last column of the ramp image). Copied now; render thread.
void splat_set_look_materials(const uint8_t *params, int ramps);
// The shore map of the look's water: width * height texels of two bytes, rows running towards +z.
// Byte 0 is the distance to the nearest shore in 1/32 world units (255 = far or beyond); byte 1
// above 127 marks a place with no water. Without a map the water is open everywhere. Copied now;
// render thread.
void splat_set_look_water(const uint8_t *rg, int width, int height);
// The point lights of the look: count rows of x, y, z and a reach in world units, at most
// SPLAT_LOOK_LAMPS; a negative reach is a light of the cool colour. Light falls off to nothing at
// the reach. Copied now; render thread.
// The drawings of the look: `layers` squares of `side` texels one after the other, one byte a
// texel: 128 leaves the surface as it is, each unit above or below is one step lighter or darker.
// A drawing smaller than `side` lies in the first texels of its rows. Copied now; render thread.
void splat_set_look_patterns(const uint8_t *r8, int side, int layers);
#define SPLAT_LOOK_LAMPS 24
void splat_set_look_lamps(const float (*lamps)[4], int count);
// The points the cut-outs of the look keep in view: count rows of x, y, z and the world height of
// the floor under the point, at most SPLAT_LOOK_CUTOUTS. Copied now; render thread.
#define SPLAT_LOOK_CUTOUTS 8
void splat_set_look_cutouts(const float (*points)[4], int count);
// A render-thread change to immutable caster geometry or its alpha mask.
void splat_static_changed(void);
// Under a look the finished picture is kept and laid on the screen again while nothing it is made
// of has changed; a moving water surface redraws only its own part, eight times a second. The
// splat, artmesh and artsurface calls notice changes themselves. A host whose effect draw
// (splat_set_effect_draw) moves calls this in every frame in which the effect is in view.
void splat_picture_changed(void);
// Diagnostics: false draws every frame anew (default true).
void splat_keep_picture(bool enabled);
void splat_enable_sun(const uint8_t ramp_indices[64][3]);
// Environment field: one RGBA8 texel a ground cell (1x1 world units, corner at the origin, rows
// of z), sampled by splat_user.glsl as u_env. What a channel holds is the consumer's business.
// Writes channel 0, 1 or 2 from width * height bytes; needs splat_enable_sun. A new size clears
// the other channels.
void splat_env_channel(int channel, const uint8_t *values, int width, int height);
void splat_init(void);
void splat_upload(const Splat_Cloud *c, const float view[16]);
void splat_set_palette(const uint32_t *pal, int n);
// RGBA atlas: rectangle, per-cell (start,count), then (x,z,range,color).
// A nonnegative color is packed RGB. A negative color points to a texel
// (packed RGB, emitter height, flicker amplitude, gain) at index -color.
void splat_set_lights(const float *data, int side);
void splat_set_view(const Splat_View *v);
// Optional depth-tested geometry contributed by the host in each colour pass.
typedef void (*Splat_EffectDraw)(const Splat_View *view, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr);
void splat_set_effect_draw(Splat_EffectDraw draw);
void splat_render_offscreen(void);
void splat_composite(Splat_Show show);
Splat_Stats splat_stats(void);

// Occluders for the next composite: things the host already drew (e.g. 2D characters). Under a
// look they must be set before splat_render_offscreen. Each is
// SPLAT_OCCLUDER_FLOATS floats: a world box — ground rectangle x0, z0, x1, z1 extruded up to
// height h — whose screen bounds are the area the drawing covers, and the world z of its foot
// (at the rectangle's middle x), whose depth decides who is in front. At most
// SPLAT_MAX_OCCLUDERS; more is fatal.
#define SPLAT_MAX_OCCLUDERS 32
#define SPLAT_OCCLUDER_FLOATS 6
void splat_set_occluders(const float *occ, int n);

// Ground overlay: flat marks laid over the composite (splat_composite with SPLAT_SHOW_ART) at their
// height in the world, after the picture and before detail crops. Every pixel of a mark is compared
// with the art grid's hardware depth: where something stands in front of the mark it is drawn at
// a fraction of its opacity. Two inputs:
//  - mask layers on a ground grid of 1x1 world cells with its corner at the world origin (x east,
//    z north): one RGBA8 colour a cell, rows of z; alpha 0 = nothing in that cell. A cell is filled
//    with its colour and gets a border just inside its edges (per layer style). Layers are drawn in
//    order, 0 first.
//  - loose rectangles, SPLAT_GROUND_RECT_FLOATS floats each: x0, z0, x1, z1, height y, line width
//    (0 = filled, else an outline that wide inside the edges), opacity factor where hidden, turn (radians
//    about the rectangle's centre, x towards z; 0 = axis-aligned), r, g, b, a.
// Each cell of the grid is at one of SPLAT_GROUND_LEVELS heights (a byte a cell); mask colours are
// drawn at the height of their cell. All of these are for the render thread, outside any pass.
#define SPLAT_GROUND_LAYERS 4
#define SPLAT_GROUND_LEVELS 8
#define SPLAT_GROUND_MAX_RECTS 8192
#define SPLAT_GROUND_RECT_FLOATS 12
typedef struct {
    float inset;          // world units cut off every edge of a cell
    float border_width;   // world units inside the (inset) edge; 0 = no border
    float border_lighten; // border colour = cell colour moved this far towards white
    float border_alpha;
    float hidden;         // opacity factor where something stands in front
} Splat_Ground_Style;
// The grid's textures take one update a frame each (sokol): a frame calls splat_ground_grid or
// splat_ground_level_cells, not both, and sets each layer at most once.
// (Re)makes the grid: every layer empty; levels: w * h bytes, the level of each cell (rows of z).
void splat_ground_grid(int w, int h, const uint8_t *levels);
void splat_ground_level_cells(const uint8_t *levels);  // w * h bytes, each < SPLAT_GROUND_LEVELS
void splat_ground_levels(const float *y, int n);       // the height of levels 0 .. n-1
// rgba: w * h * 4 bytes (copied now). cells: x0, z0, x1, z1 (x1, z1 exclusive), the only cells
// that may be coloured; the overlay covers just that rectangle. NULL rgba empties the layer.
void splat_ground_layer(int layer, const uint8_t *rgba, const int cells[4]);
void splat_ground_layer_style(int layer, Splat_Ground_Style s);
// world units along the line of sight a mark may lie behind the scene and still count as in front
// (marks lie on the surfaces they mark; default 0)
void splat_ground_bias(float world);
// the rectangles drawn from now on; more than SPLAT_GROUND_MAX_RECTS is fatal
void splat_ground_rects(const float *rows, int n);
// The overlay over a picture that splat_composite did not draw (a flat top-down view of the host's):
// with this world -> clip matrix (column-major, orthographic), inside the host's pass, without the
// depth test.
void splat_ground_draw_flat(const float clip_from_world[16]);

// Chunked static worlds: copies of prototype clouds placed by translation into a grid of
// square chunks on x/z. splat_chunks_upload sorts each chunk back to front for the view
// direction, orders the chunks back to front, uploads one buffer and frees the CPU copy.
// Each frame only chunks whose bounds reach the view are drawn.
typedef struct Splat_Chunks Splat_Chunks;
// Levels of detail: level 0 is the placed splats; level l >= 1 merges them on a grid of cell
// SPLAT_LOD_CELL0 * 2^(l-1) (moment-matched: mean, covariance with spread, mean colour). A
// frame draws the coarsest level whose cell is no larger than one samples pixel.
#define SPLAT_LOD_LEVELS 6
#define SPLAT_LOD_CELL0 0.25f
// level 1's merge cell for worlds baked from now on (default SPLAT_LOD_CELL0); a host whose
// splats are finer than the default cell (e.g. at a small art pixel) sets a smaller one
void splat_set_lod_cell0(float cell);
Splat_Chunks *splat_chunks_new(float chunk_size, float x0, float z0, int nx, int nz);
void splat_chunks_add(Splat_Chunks *ch, const Splat_Cloud *proto, const float offset[3]);
// rows already in world space (SPLAT_FLOATS each), static
void splat_chunks_add_rows(Splat_Chunks *ch, const float *rows, uint32_t n);
uint64_t splat_chunks_count(const Splat_Chunks *ch);
void splat_chunks_upload(Splat_Chunks *ch, const float view[16], const uint32_t *pal, int pal_n, float radius);
// The same in two halves: bake (sort, levels, bounds; CPU only, touches no GPU or shared state,
// so it may run on any thread; consumes ch) and upload (GPU buffer, main thread; consumes baked).
typedef struct Splat_Baked Splat_Baked;
Splat_Baked *splat_chunks_bake(Splat_Chunks *ch, const float view[16]);
void splat_baked_upload(Splat_Baked *baked, const uint32_t *pal, int pal_n, float radius);

// Chunk worlds that change: the same grid, but every chunk has its own GPU buffer and is baked and
// replaced on its own, so an edit costs one chunk. splat_world_begin (main thread) replaces the
// static cloud with an empty grid, drawn back to front for the direction of `view`.
// splat_chunk_bake sorts one chunk's rows (world space, SPLAT_FLOATS each, static; malloc'd, taken
// over; n may be 0) for the view direction and builds its levels: CPU only, any thread.
// splat_world_set_chunk (main thread) puts the result at grid cell (cx, cz) in place of what was
// there and consumes it; splat_chunk_baked_free drops a result that is not wanted any more.
typedef struct Splat_Chunk_Baked Splat_Chunk_Baked;
void splat_world_begin(float chunk_size, float x0, float z0, int nx, int nz, const float view[16], const uint32_t *pal,
                       int pal_n, float radius);
Splat_Chunk_Baked *splat_chunk_bake(float *rows, uint32_t n, const float view[16]);
void splat_world_set_chunk(int cx, int cz, Splat_Chunk_Baked *baked);
void splat_chunk_baked_free(Splat_Chunk_Baked *baked);

// Skinned clouds (every splat kind 12, carried by bones): uploaded at rest; each instance has
// its own bone matrices (12 floats a bone: 3x3 rotation by rows, then translation), drawn with
// depth test and an opaque cut after the static cloud.
#define SPLAT_MAX_BONES 64
#define SPLAT_MAX_SKIN_INSTANCES 4096
int splat_skin_add_model(const Splat_Cloud *c);
// puts other splats in a model's place (the same number of bones); its instances stay as they are
void splat_skin_set_model(int model, const Splat_Cloud *c);
int splat_skin_add_instance(int model);
// an instance draws another model from now on (its bones must be set again before it is drawn)
void splat_skin_set_instance_model(int instance, int model);
void splat_skin_set_bones(int instance, const float *bones, int bone_n);
// bounding sphere of an instance in world space, for culling (radius <= 0: always drawn)
void splat_skin_set_bounds(int instance, const float center[3], float radius);
// pulls every splat of an instance towards rgb by a (0..1; 0, the default, leaves its colours alone)
void splat_skin_set_tint(int instance, const float rgba[4]);
// Own palettes: a look that keeps its colours apart from the scene's. A skinned model given an
// own palette is resolved against that palette and its dither wherever its splats make up at
// least half of an art pixel. At most SPLAT_MAX_OWN_PALETTES; returns the palette's number (>= 1).
#define SPLAT_MAX_OWN_PALETTES 15
int splat_palette_add(const uint32_t *pal, int n, float dither);
// a model's splats are resolved against own palette `palette` (0, the default: the scene's)
void splat_skin_set_model_palette(int model, int palette);
// Resolve a blended model on the output pixel grid, retaining scene occlusion.
void splat_skin_set_model_physical_pixels(int model);
// A blended model: its instances are drawn back to front with alpha blending, after everything
// else, instead of out of order with the opaque cut. Each instance is sorted by depth on the
// CPU from the model's rows (c: the cloud the model was made from; its rows are copied) and
// holds the sorted rows in a buffer of its own; it is sorted again only when its bones turn or
// move against each other, or the view direction changes.
void splat_skin_set_model_blended(int model, const Splat_Cloud *c);
// A blended model's splats are tested against the hardware depth, and written to it, `lead` world
// units nearer the eye than they are (0, the default: where they are). A splat has one depth for
// its whole quad, the depth of its centre: a broad flat splat of the ground reaches up the screen
// with the depth of its centre and so hides the lowest pixels of what stands on the ground just
// behind that centre. The lead is the allowance for that; the model shows through anything that
// stands less than `lead` in front of it.
void splat_skin_set_model_lead(int model, float lead);
// out = (rotation yaw about +y, then translation) applied after each bone of frame `frame`
void splat_bones_place(float *out, const float *frame, int bone_n, float yaw, const float pos[3]);

// Builds a Splat_View from a cloud's embedded reference camera. Fatal if none.
Splat_View splat_view_from_cloud_camera(const Splat_Cloud *c);

// Orthographic view looking at `target` from yaw/pitch (radians, as ink-studio's
// viewMatrix), with `art_world` world units per art pixel and an art grid of
// art_w x art_h. The target is snapped to the art-pixel lattice of the view plane
// so panning moves the picture by whole art pixels; the dither phase follows.
Splat_View splat_view_ortho(float yaw, float pitch, const float target[3], float art_world, int art_w, int art_h,
                            float radius, float dither);

// Oblique "top-down" projection on a cell grid (x east, z north, y up): the ground plane maps
// to the screen without foreshortening (screen x = x, screen up = z + k * y), so every cell is
// square on screen and ground picking is the inverse of a plain 2D top-down view; heights rise
// up the screen by k per unit. Depth runs along the line of sight (down and north).
Splat_View splat_view_oblique(float k, const float target[3], float art_world, int art_w, int art_h, float radius,
                              float dither);

#endif

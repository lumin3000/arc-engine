// splat_user.glsl — the hooks splat.glsl calls at its extension points. This is the engine's
// own copy: every hook leaves the engine's result as it is. A consumer keeps a file of the same
// name next to its other shaders, copies it and splat.glsl into a build directory and compiles
// the copy there (see the note at the top of splat.glsl).
//
// A hook may read the uniforms, textures, inputs and helper functions of the stage it is
// included in; they are declared above its @include_block.

// Lighting pass of the resolve (fs_resolve_post, fs_resolve_layer_post).
@block splat_user_resolve
// x = share of the palette dither a pixel of this material class takes, y = share of the finish dither.
vec2 splat_user_dither(float material) { return vec2(1.0); }
// Share of the sun that reaches the pixel (0..1); `shadow` is what the cast shadows leave.
float splat_user_sun_share(vec3 world, float shadow) { return shadow; }
// Light level of the pixel (0 dark .. about 1 full sun); `level` is the engine's.
float splat_user_light_level(SplatLitPixel lit, float level) { return level; }
// May replace the lit colour of the pixel. Returns true to leave out the engine's surface grain.
// `sheen` is handed to splat_user_grade.
bool splat_user_surface(SplatLitPixel lit, inout vec3 col, out float sheen) { sheen = 0.0; return false; }
// Runs after the surface grain: anything that lies over the surface.
void splat_user_cover(SplatLitPixel lit, inout vec3 col) {}
// Final grade of the lit colour. Returns false to take the engine's: the sky tint and the local lights.
bool splat_user_grade(SplatLitPixel lit, float sheen, inout vec3 col) { return false; }
// Under a look (Splat_Look): whether a lit surface of this material class, one that names no ramp,
// is held to the ramp nearest its own colour.
bool splat_user_look_nearest_ramp(float material) { return false; }
@end

// Art mesh vertex stage, for vertices tagged SPLAT_MESH_TAG_USER_FIRST..LAST. May change the
// colour, the albedo UV (uv.z = 1 samples the albedo), the material class and the facet shading.
@block splat_user_artmesh_vs
void splat_user_mesh_vertex(float tag, inout vec3 surfaceColor, inout vec3 uv, inout float material, inout float facetLit) {}
@end

// Art mesh fragment stage, for fragments that sample the albedo: `tile` is the texel, `albedo`
// its colour after the instance's value tint, `baseCol` the engine's result.
@block splat_user_artmesh_fs
vec3 splat_user_mesh_texel(vec4 tile, vec3 albedo, vec3 baseCol) { return baseCol; }
@end

// Art surface vertex stage: material class of a face of this surface kind; `engineClass` is the engine's.
@block splat_user_artsurface_vs
float splat_user_surface_material(float kind, float engineClass) { return engineClass; }
@end

// Art surface fragment stage: colour of a face of this surface kind; `col` is the base tone, or
// the atlas ink of a cutout face.
// splat_user_surface_object is the face's object code for look-inked outlines (engine_api.md):
// 0..126, negative for none; it is only called when the consumer turned object codes on with
// artsurface_object_codes. `materialTag` is the face's raw material byte (material.a * 255),
// `viewNormal` the face normal in view space oriented towards the camera and `worldUp` the
// world's up direction in view space, so dot(viewNormal, worldUp) is the world-space
// up-facingness of the face. The hook may also read the stage inputs (world, info).
@block splat_user_artsurface_fs
vec3 splat_user_surface_colour(int kind, vec3 col) { return col; }
float splat_user_surface_object(float kind, float materialTag, vec3 viewNormal, vec3 worldUp) { return -1.0; }
@end

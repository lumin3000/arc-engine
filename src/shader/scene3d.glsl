// scene3d: instanced boxes under a perspective camera with one directional
// light and one shadow map. Two programs: the lit pass and the depth-only
// shadow pass. Both take the unit cube in buffer 0 and one model matrix and
// colour per instance in buffer 1.

@vs vs
layout(binding=0) uniform scene3d_vs_params {
    mat4 view_proj;
    mat4 light_view_proj;
};
in vec3 position;
in vec3 normal;
in vec4 inst_m0;
in vec4 inst_m1;
in vec4 inst_m2;
in vec4 inst_m3;
in vec4 inst_color;
out vec4 color;
out vec3 world_normal;
out vec4 light_pos;
void main() {
    mat4 model = mat4(inst_m0, inst_m1, inst_m2, inst_m3);
    vec4 world = model * vec4(position, 1.0);
    gl_Position = view_proj * world;
    // Boxes are scaled per axis: normals need the inverse scale.
    vec3 scale2 = vec3(dot(inst_m0.xyz, inst_m0.xyz), dot(inst_m1.xyz, inst_m1.xyz), dot(inst_m2.xyz, inst_m2.xyz));
    world_normal = mat3(model) * (normal / scale2);
    color = inst_color;
    light_pos = light_view_proj * world;
}
@end

@fs fs
layout(binding=1) uniform scene3d_fs_params {
    vec4 sun_dir;      // xyz: direction towards the sun, w: 1 when shadows are on
    vec4 sun_color;    // rgb, w: ambient strength
    vec4 shadow_info;  // x: 1 / shadow map size
};
@image_sample_type shadow_map depth
@sampler_type shadow_smp comparison
layout(binding=0) uniform texture2D shadow_map;
layout(binding=0) uniform sampler shadow_smp;
in vec4 color;
in vec3 world_normal;
in vec4 light_pos;
out vec4 frag_color;

float shadow_term(vec3 n) {
    if (sun_dir.w < 0.5) return 1.0;
    vec3 p = light_pos.xyz / light_pos.w;
    vec2 uv = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || p.z > 1.0) return 1.0;
    float texel = shadow_info.x;
    float sum = 0.0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            sum += texture(sampler2DShadow(shadow_map, shadow_smp), vec3(uv + vec2(float(x), float(y)) * texel, p.z));
        }
    }
    return sum / 9.0;
}

void main() {
    vec3 n = normalize(world_normal);
    float facing = max(dot(n, sun_dir.xyz), 0.0);
    float lit = facing * shadow_term(n);
    vec3 light = sun_color.rgb * lit + vec3(sun_color.w);
    frag_color = vec4(color.rgb * light, color.a);
}
@end

@vs vs_shadow
layout(binding=0) uniform scene3d_shadow_params {
    mat4 light_view_proj;
};
in vec3 position;
in vec4 inst_m0;
in vec4 inst_m1;
in vec4 inst_m2;
in vec4 inst_m3;
void main() {
    gl_Position = light_view_proj * (mat4(inst_m0, inst_m1, inst_m2, inst_m3) * vec4(position, 1.0));
}
@end

@fs fs_shadow
void main() {}
@end

@program scene3d vs fs
@program scene3d_shadow vs_shadow fs_shadow

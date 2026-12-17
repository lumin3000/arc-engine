// Portions are ported from ink-studio by siliconjungle (MIT, Copyright (c) 2026 siliconjungle;
// full notice in src/bedrock/splat/LICENSE.ink-studio): the palette resolve is src/pixel-look.js
// PixelLook.glsl, the projection and falloff follow cli/render.js.
// splat.glsl — Gaussian splat rendering and palette pixel resolve.
//
// Programs:
//   splat    — one instanced quad per splat; the vertex stage projects the splat's 3D
//              covariance to a screen-space ellipse (orthographic view), the fragment stage
//              evaluates the Gaussian. Two colour targets: 0 = colour (blended by alpha),
//              1 = normalised depth in .r (blended by alpha for solid splats only); .g and .b
//              carry the own palette of the splats that drew the pixel (see fs_splat).
//   resolve  — palette resolve of a 2x samples target into the art grid: 2x2 palette
//              vote, ordered dither on the native picture, body-coloured outer contour. A pixel
//              drawn by splats with an own palette is resolved against that palette.
//   blit     — nearest-neighbour copy of a target into a viewport.
//
// Extension points: splat_user.glsl supplies the hooks named splat_user_* that the stages below
// call at fixed places. The file in this directory leaves every result as the engine made it. A
// consumer copies splat.glsl and its own splat_user.glsl into a build directory and compiles the
// copy, so @include finds the consumer's file.
//
// Pixel coordinates in every pass are "y-up": row 0 is the lowest screen row. Storage rows
// differ per backend (origin_top_left), so passes convert with u_flip where they address
// texels or compute ordered-dither phases.

@ctype mat4 Splat_Mat4
@ctype vec4 Splat_Vec4

// Material classes: what a geometry pass writes to the surface buffer (.w) for the lighting pass
// of the resolve. The lighting pass treats every user class as plain; what sets one apart is up
// to the hooks of splat_user.glsl.
@block splat_material
const float SPLAT_MATERIAL_PAINTED_MIN = 0.5;   // below: left unlit. [0.5, 1): painted detail, which keeps its
const float SPLAT_MATERIAL_PAINTED_MAX = 0.999; // own values the more the nearer it is to 0.5
const float SPLAT_MATERIAL_PLAIN = 1.0;         // lit through the palette ramp nearest its colour
const float SPLAT_MATERIAL_USER_A = 1.5;        // user classes A and B: each is the open interval
const float SPLAT_MATERIAL_USER_A_MIN = 1.35;   // between its MIN and MAX
const float SPLAT_MATERIAL_USER_A_MAX = 1.65;
const float SPLAT_MATERIAL_USER_B = 1.75;
const float SPLAT_MATERIAL_USER_B_MIN = 1.65;
const float SPLAT_MATERIAL_USER_B_MAX = 1.95;
const float SPLAT_MATERIAL_RAMP_FIRST = 2.0;    // 2..65: palette ramp (value - 2); the fraction is its reference stop
const float SPLAT_MATERIAL_USER_C = 125.0;      // user classes C and D
const float SPLAT_MATERIAL_USER_D = 126.0;
const float SPLAT_MATERIAL_EMISSIVE = 127.0;    // left unlit
// Vertex tags of the art mesh (colour alpha * 255) in this range are read by splat_user.glsl.
const float SPLAT_MESH_TAG_USER_FIRST = 248.0;
const float SPLAT_MESH_TAG_USER_LAST = 254.0;
// Surface kinds of the art surface (material byte 0) the engine draws itself; the rest are the user's.
const int SPLAT_SURFACE_KIND_CUTOUT = 14;       // the face is cut to the alpha of its atlas tile
const int SPLAT_SURFACE_KIND_SMOOTH = 15;       // dark.rgb carries a model-space normal
@end

@include splat_user.glsl

@block local_light_inputs
@image_sample_type lamp_cells unfilterable_float
layout(binding=1) uniform texture2D lamp_cells;
@sampler_type lamp_smp nonfiltering
layout(binding=1) uniform sampler lamp_smp;
@end

@block local_light
vec3 surface_normal(mat3 shape, vec3 towardsEye) {
    // Longest cofactor is perpendicular to the plane of the elliptical splat.
    vec3 a=cross(shape[0],shape[1]), b=cross(shape[1],shape[2]), c=cross(shape[2],shape[0]);
    vec3 n=dot(a,a)>dot(b,b)?a:b;
    if(dot(c,c)>dot(n,n)) n=c;
    return dot(n,towardsEye)<0.0 ? -normalize(n+vec3(0,1e-20,0)) : normalize(n+vec3(0,1e-20,0));
}
vec3 unpack_normal(float packedNormal) {
    int bits=int(packedNormal)-1;
    vec2 p=vec2(bits&255,(bits>>8)&255)/127.5-1.0;
    vec3 n=vec3(p,1.0-abs(p.x)-abs(p.y));
    n.xy+=mix(vec2(1),vec2(-1),greaterThanEqual(n.xy,vec2(0)))*max(0.0,-n.z);
    return normalize(n);
}
void lamp_shade(vec3 pos, mat3 shape, vec3 normal) {
    ivec2 cell=ivec2(floor(pos.xz)-lampOrigin.xy);
    if(any(lessThan(cell,ivec2(0))) || any(greaterThanEqual(cell,ivec2(lampFrame.xy)))) return;
    int width=textureSize(sampler2D(lamp_cells,lamp_smp),0).x;
    int header=1+cell.y*int(lampFrame.x)+cell.x;
    // The third component of the light span is the local floor elevation.
    vec3 span=texelFetch(sampler2D(lamp_cells,lamp_smp),ivec2(header%width,header/width),0).xyz;
    if(span.z>0.0 && pos.y<span.z-.04) return;
    if(span.y<0.5) return;
    vec3 n=normal;
    if(dot(n,n)<0.1) n=surface_normal(shape,vec3(view[0][2],view[1][2],view[2][2]));
    vec3 energy=vec3(0);
    for(int i=0;i<int(span.y);i++){
        int index=int(span.x)+i;
        vec4 lamp=texelFetch(sampler2D(lamp_cells,lamp_smp),ivec2(index%width,index/width),0);
        vec4 profile=vec4(lamp.w,lampFrame.w,.025,1.0);
        if(lamp.w<0.0){
            int p=int(-lamp.w);
            profile=texelFetch(sampler2D(lamp_cells,lamp_smp),ivec2(p%width,p/width),0);
        }
        vec3 delta=vec3(lamp.x,profile.y+span.z,lamp.y)-pos;
        float distanceToLight=length(delta);
        float atten=max(0.0,1.0-distanceToLight/lamp.z);
        float direct=max(0.0,dot(n,delta/max(.001,distanceToLight)));
        int rgb=int(profile.x);
        vec3 color=vec3(rgb>>16,(rgb>>8)&255,rgb&255)/255.0;
        float phase=lampFrame.z+dot(floor(lamp.xy),vec2(1.7,2.1));
        float flicker=profile.w*(1.0+profile.z*sin(5.0*phase));
        energy+=color*atten*atten*(.15+1.40*direct)*flicker;
    }
    if(max(energy.r,max(energy.g,energy.b))<.009) return;
    v_col.rgb+=min(energy,vec3(1.6))*(.14+.72*v_col.rgb);
    v_lit=1.0;
}
@end

@block art_projection
void project_surface(vec3 world, out float normalizedDepth) {
    vec3 eye = mat3(view) * world;
    float pz = eye.z + view[3][2];
    vec2 ndc = (dep.z * eye.xy + cam.xy) / cam.zw * 2.0 - 1.0;
    gl_Position = vec4(ndc, clamp((-pz - zr.x) * zr.y - zr.w, 0.0, 1.0), 1.0);
    normalizedDepth = clamp((-pz - (dep.x - dep.y)) / (2.0 * dep.y), 0.0, 1.0);
}
@end

@block splat_project
// Projects one splat (world position, density, covariance, packed colour) into the target and
// fills the flat outputs. Uniforms: view, cam, dep, zr (declared by the including stage).
void splat_project(int corner, vec3 pos, float al, float c00, float c01, float c02, float c11, float c12, float c22, float pk, vec3 planeNormal, bool planar) {
    bool ground = al == -5.0;  // SPLAT_GROUND_DAB
    if (ground) al = 4.0;
    v_lit=0.0;
    vec2 sgn = vec2((corner & 1) != 0 ? 1.0 : -1.0, (corner & 2) != 0 ? 1.0 : -1.0);
    vec3 xa = vec3(view[0][0], view[1][0], view[2][0]);
    vec3 ya = vec3(view[0][1], view[1][1], view[2][1]);
    vec3 za = vec3(view[0][2], view[1][2], view[2][2]);
    float pz = dot(za, pos) + view[3][2];
    float focal = dep.z;
    vec3 a = focal * xa;
    vec3 b = focal * ya;
    vec3 u = vec3(c00 * a.x + c01 * a.y + c02 * a.z, c01 * a.x + c11 * a.y + c12 * a.z, c02 * a.x + c12 * a.y + c22 * a.z);
    vec3 w = vec3(c00 * b.x + c01 * b.y + c02 * b.z, c01 * b.x + c11 * b.y + c12 * b.z, c02 * b.x + c12 * b.y + c22 * b.z);
    float A = dot(a, u) + 0.15;
    float B = dot(b, u);
    float C = dot(b, w) + 0.15;
#ifdef SOFT_LAYER
    // Change just the smaller eigenvalue. Bounds are scaled to this target's pixel pitch.
    if (splatOptions.y > 0.0 || splatOptions.z > 0.0) {
        float gap = length(vec2(A-C, 2.0*B));
        float minor = max(0.0, (A+C-gap)*0.5);
        float sigma = max(sqrt(minor), splatOptions.y);
        if (splatOptions.z > 0.0) sigma = min(sigma, splatOptions.z);
        float change = sigma*sigma-minor;
        if (gap > 1e-6) {
            vec2 axis = vec2(A-C, 2.0*B)/gap;
            A += change * (1.0-axis.x)*0.5;
            C += change * (1.0+axis.x)*0.5;
            B -= change * axis.y*0.5;
        } else {
            A += change;
            C += change;
        }
    }
#endif
    float det = A * C - B * B;
    if (al <= 0.0 || pz > -dep.w || det <= 0.0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        v_rel = vec2(0.0); v_conic = vec3(0.0); v_col = vec4(0.0); v_dn = 1.0;
        return;
    }
    // how many sigmas out the fragment stage can still draw: it drops everything past 3 sigma
    // (pw < -4.5), and a solid splat (al >= 1) wherever al * exp(pw) <= 0.38, where its
    // smoothstep is 0. Solid splats are most of a world and end well inside 3 sigma (2.17 at
    // density 4), so their quads are that much smaller and the fill with them.
    float k = al >= 1.0 && splatOptions.x == 0.0 ? min(3.0, sqrt(2.0 * log(al / 0.38))) : 3.0;
    vec2 ext = vec2(min(k * sqrt(A), 2048.0), min(k * sqrt(C), 2048.0));
    vec2 rel = focal * vec2(dot(xa, pos), dot(ya, pos));
    // the quad is a little larger than that so its edge never decides a fragment: the cuts in
    // the fragment stage do
    vec2 corner_px = rel + cam.xy + sgn * (ext * 1.02 + 0.5);
    vec2 ndc = corner_px / cam.zw * 2.0 - 1.0;
    // The Gaussian still has its elliptical footprint, but each corner lies on the
    // ground plane. Both the camera and sun pass interpolate the same surface depth.
    if (ground || planar) {
        vec3 n = mat3(view) * planeNormal;
        vec2 eyeOffset = sgn * (ext * 1.02 + 0.5) / focal;
        if (abs(n.z) > 0.0001) pz -= dot(n.xy, eyeOffset) / n.z;
    }
    // hardware depth: farther = larger, over the whole scene depth range
    float zd = clamp((-pz - zr.x) * zr.y - zr.w, 0.0, 1.0);
#ifdef SOFT_LAYER
    // Adjacent coplanar triangles can round their interpolated depth differently.
    // Resolve ties within two depth ULPs on authored decals, leaving geometry in place.
    if (planar) zd = max(0.0, zd - 2.0 * exp2(floor(log2(max(zd, 1e-20))) - 23.0));
#endif
    gl_Position = vec4(ndc, zd, 1.0);
    v_rel = rel;
    v_conic = vec3(C / det, -B / det, A / det);
    v_col = vec4(mod(pk, 256.0) / 255.0, mod(floor(pk / 256.0), 256.0) / 255.0, floor(pk / 65536.0) / 255.0, ground ? -al : al);
    v_dn = clamp((-pz - (dep.x - dep.y)) / (2.0 * dep.y), 0.0, 1.0);
}

// SPLAT_FLAT_PATCH in splat.h. Project actual corners so intersecting faces share
// a straight edge and hardware depth varies continuously across the surface.
bool is_flat_patch(float density) { return density == -4.0; }
void project_patch(int vertex, vec3 center, vec3 halfExtent, mat3 rotation, float pk) {
    vec2 uv = vec2((vertex & 1) == 0 ? -1.0 : 1.0, (vertex & 2) == 0 ? -1.0 : 1.0);
    vec3 axes = halfExtent.x == 0.0 ? vec3(0, uv.y, uv.x) :
                halfExtent.y == 0.0 ? vec3(uv.x, 0, uv.y) : vec3(uv.x, uv.y, 0);
    vec3 world = center + rotation * (axes * halfExtent);
    project_surface(world, v_dn);
    v_rel = vec2(0);
    v_conic = vec3(0);
    vec3 rgb = vec3(mod(pk, 256.0), mod(floor(pk / 256.0), 256.0), floor(pk / 65536.0));
    v_col = vec4(rgb / 255.0, 4.0);
    v_lit = 0.0;
}
@end

@block vertex_splat
layout(binding=0) uniform vs_splat_params {
    mat4 view;      // world -> view (column-major); only its rotation rows are used for x/y
    vec4 cam;       // x = screen offset Cx, y = screen offset Cy (target px), z = target width px, w = target height px
    vec4 dep;       // x = eye distance, y = depth radius, z = focal px, w = near
    vec4 zr;        // x = hardware depth near (view distance), y = 1 / depth range, w = how much nearer these
                    // splats are tested and written than they are (share of the depth range)
    vec4 splatOptions; // x: use Gaussian opacity for solid points
    vec4 lampOrigin;
    vec4 lampFrame; // map width, height, animation seconds, flame height
};
@include_block local_light_inputs

in vec4 a_pos;   // x y z density
in vec4 a_cov0;  // c00 c01 c02 packed rgb
in vec4 a_cov1;  // c11 c12 c22 kind

#if defined(ART_POST) || defined(SOFT_LAYER)
in vec4 a_material;
#endif
@include_block splat_material
// Everything the fragment stage needs is constant per splat (flat): the fragment's offset from
// the centre is formed from gl_FragCoord there, so a view moved by whole pixels reproduces
// every fragment bit for bit.
flat out vec2 v_rel;    // splat centre minus the screen offset, target px (y-up)
flat out vec3 v_conic;
flat out vec4 v_col;
flat out float v_lit;
out float v_dn;
#ifdef ART_POST
flat out vec4 v_receiver;
#endif

@include_block art_projection
@include_block splat_project
@include_block local_light

void main() {
    vec3 pos=a_pos.xyz;
    float flame=max(0.0,-a_cov1.w);
    if(flame>0.0) {
        float phase=lampFrame.z+dot(floor(pos.xz),vec2(1.7,2.1));
        pos.x+=flame*.035*sin(phase*5.0);
        pos.y+=flame*.045*sin(phase*7.0);
    }
    bool planar = false;
    vec3 planeNormal = vec3(0,1,0);
#ifdef SOFT_LAYER
    planar = a_material.w > 0.0;
    if (planar) {
        planeNormal = unpack_normal(a_material.w);
        // An octahedral UNORM8 pair has no exact zero in its signed coordinates.
        // Restore the cardinal planes before projecting a decal onto its host face.
        vec3 cardinal = round(planeNormal);
        if (length(planeNormal-cardinal) < 0.006) planeNormal = cardinal;
    }
#endif
    if (is_flat_patch(a_pos.w))
        project_patch(gl_VertexIndex, pos, sqrt(vec3(a_cov0.x, a_cov1.x, a_cov1.z)), mat3(1.0), a_cov0.w);
    else splat_project(gl_VertexIndex, pos, a_pos.w, a_cov0.x, a_cov0.y, a_cov0.z, a_cov1.x, a_cov1.y, a_cov1.z, a_cov0.w, planeNormal, planar);
    if(flame==0.0 && lampFrame.x>0.0) {
        mat3 shape=mat3(a_cov0.xyz,vec3(a_cov0.y,a_cov1.xy),vec3(a_cov0.z,a_cov1.yz));
        lamp_shade(pos,shape,vec3(0));
    }
#ifdef ART_POST
    mat3 cov=mat3(a_cov0.xyz,vec3(a_cov0.y,a_cov1.xy),vec3(a_cov0.z,a_cov1.yz));
    vec3 normal=a_material.w>0.0?unpack_normal(a_material.w):surface_normal(cov,vec3(view[0][2],view[1][2],view[2][2]));
    vec3 vn=mat3(view)*normal;
    v_receiver=vec4(vn.z<0.0?-vn.xy:vn.xy,0,flame>0.0 ? SPLAT_MATERIAL_EMISSIVE : SPLAT_MATERIAL_PLAIN+a_material.x+(a_material.x>0.0 ? .125*(1.0+a_material.y) : 0.0));
#endif
}
@end
@vs vs_splat
@include_block vertex_splat
@end
@vs vs_splat_post
#define ART_POST 1
@include_block vertex_splat
@end

@block vertex_splat_skin
layout(binding=0) uniform vs_splat_params {
    mat4 view;
    vec4 cam;
    vec4 dep;
    vec4 zr;        // z = bone texture row of this instance
    vec4 splatOptions; // x: use Gaussian opacity for solid points
    vec4 lampOrigin;
    vec4 lampFrame;
};
@include_block local_light_inputs
@image_sample_type bone_tex unfilterable_float
layout(binding=0) uniform texture2D bone_tex;
@sampler_type bone_smp nonfiltering
layout(binding=0) uniform sampler bone_smp;

in vec4 a_pos;   // x y z density (rest pose)
in vec4 a_cov0;  // c00 c01 c02 packed rgb
in vec4 a_cov1;  // c11 c12 c22 kind
in vec4 a_bone;  // bone, second bone, second bone share, unused

flat out vec2 v_rel;
flat out vec3 v_conic;
flat out vec4 v_col;
flat out float v_lit;
out float v_dn;
#ifdef ART_POST
flat out vec4 v_receiver;
#endif

@include_block art_projection
@include_block splat_project
@include_block local_light

// bone b of this instance: rows of [R | t]
void bone_rows(int b, out vec4 r0, out vec4 r1, out vec4 r2) {
    int row = int(zr.z);
    r0 = texelFetch(sampler2D(bone_tex, bone_smp), ivec2(b * 3, row), 0);
    r1 = texelFetch(sampler2D(bone_tex, bone_smp), ivec2(b * 3 + 1, row), 0);
    r2 = texelFetch(sampler2D(bone_tex, bone_smp), ivec2(b * 3 + 2, row), 0);
}

void main() {
    vec4 r0, r1, r2;
    bone_rows(int(a_bone.x), r0, r1, r2);
    vec4 p = vec4(a_pos.xyz, 1.0);
    vec3 x = vec3(dot(r0, p), dot(r1, p), dot(r2, p));
    if (a_bone.z > 0.0) {
        vec4 s0, s1, s2;
        bone_rows(int(a_bone.y), s0, s1, s2);
        x += (vec3(dot(s0, p), dot(s1, p), dot(s2, p)) - x) * a_bone.z;
    }
    // shape follows the first bone: R S R^T (as K.bones.posed)
    mat3 S = mat3(a_cov0.x, a_cov0.y, a_cov0.z, a_cov0.y, a_cov1.x, a_cov1.y, a_cov0.z, a_cov1.y, a_cov1.z);
    mat3 R = transpose(mat3(r0.xyz, r1.xyz, r2.xyz));
    mat3 Sp = R * S * transpose(R);
    if (is_flat_patch(a_pos.w))
        project_patch(gl_VertexIndex, x, sqrt(vec3(a_cov0.x, a_cov1.x, a_cov1.z)), R, a_cov0.w);
    else splat_project(gl_VertexIndex, x, a_pos.w, Sp[0][0], Sp[0][1], Sp[0][2], Sp[1][1], Sp[1][2], Sp[2][2], a_cov0.w, R[1], false);
    if(lampFrame.x>0.0) {
        vec3 n=a_bone.w>0.0 ? normalize(R*unpack_normal(a_bone.w)) : vec3(0);
        lamp_shade(x,Sp,n);
    }
#ifdef ART_POST
    vec3 normal=a_bone.w>0.0?normalize(R*unpack_normal(a_bone.w)):surface_normal(Sp,vec3(view[0][2],view[1][2],view[2][2]));
    vec3 vn=mat3(view)*normal;
    v_receiver=vec4(vn.z<0.0?-vn.xy:vn.xy,0,1.0+floor(a_cov1.w/16.0));
#endif
}
@end
@vs vs_splat_skin
@include_block vertex_splat_skin
@end
@vs vs_splat_skin_post
#define ART_POST 1
@include_block vertex_splat_skin
@end

@block body_splat
layout(binding=1) uniform fs_splat_params {
    vec4 frag;      // x = screen offset Cx, y = Cy, z = target height px, w = 1 if storage origin is top-left
    vec4 mode;      // x = 1: opaque cut (alpha >= 0.5 drawn whole, the rest dropped), for splats drawn out of order;
                    // y = own palette of these splats (0 = the scene's)
    vec4 tint;      // rgb = colour the splats are pulled towards, a = how far (0 = their own colour)
};
flat in vec2 v_rel;
flat in vec3 v_conic;
flat in vec4 v_col;
flat in float v_lit;
in float v_dn;
#ifdef ART_POST
flat in vec4 v_receiver;
#endif
#ifdef CASTER
layout(location=0) out vec4 frag_caster;
#else
layout(location=0) out vec4 frag_color;
#ifdef SOFT_LAYER
#ifdef ART_POST
layout(location=1) out vec4 soft_surface;
#endif
#else
layout(location=1) out vec4 frag_depth;
#ifdef ART_POST
layout(location=2) out vec4 frag_geometry;
layout(location=3) out vec4 frag_surface;
#endif
#endif
#endif

#ifdef SOFT_LAYER
float gaussianSample(vec2 d, float gain) {
    float weight = -0.5 * (v_conic.x*d.x*d.x + v_conic.z*d.y*d.y) - v_conic.y*d.x*d.y;
    return weight < -4.5 || weight > 0.0 ? 0.0 : min(0.99, gain * exp(weight));
}
#endif

void main() {
    vec2 fc = vec2(gl_FragCoord.x, frag.w > 0.5 ? frag.z - gl_FragCoord.y : gl_FragCoord.y);
    vec2 d = (fc - frag.xy) - v_rel;
    float dx = d.x, dy = d.y;
    float pw = -0.5 * (v_conic.x * dx * dx + v_conic.z * dy * dy) - v_conic.y * dx * dy;
#ifdef SOFT_LAYER
    if (mode.w == 0.0 && (pw > 0.0 || pw < -4.5)) discard;
#else
    if (pw > 0.0 || pw < -4.5) discard;
#endif
    bool ground = v_col.a < 0.0;
    float al = abs(v_col.a);
    float gg = al * exp(pw);
    float a = min(0.99, gg);
    bool solid = al >= 1.0;
    if (solid && mode.z == 0.0) a = 0.99 * smoothstep(0.38, 0.62, gg);
#ifdef SOFT_LAYER
    if (mode.w > 0.0) {
        a = 0.25 * (gaussianSample(d+vec2(-.25,-.25), al) + gaussianSample(d+vec2(.25,-.25), al)
                  + gaussianSample(d+vec2(-.25,.25), al) + gaussianSample(d+vec2(.25,.25), al));
    }
#endif
    if (a < 0.004) discard;
    // Adjacent ground footprints overlap on the same plane. A translucent rim
    // can otherwise write depth before the neighbour fills in the background.
    if (ground || mode.x > 0.5) {
        if (a < 0.5) discard;
        a = 1.0;
    }
#ifdef CASTER
    frag_caster = caster_value(v_dn, v_receiver.w);
#else
#ifdef SOFT_LAYER
    frag_color = vec4(min(v_col.rgb, vec3(1.0)) * a, a);
#ifdef ART_POST
    soft_surface = vec4(v_receiver.xy, 2.0 * v_dn - 1.0, v_receiver.w);
#endif
#else
    #ifdef ART_POST
    frag_geometry=vec4(0);
    frag_surface=vec4(v_receiver.xy,2.0*v_dn-1.0,v_receiver.w);
    #endif
    frag_color = vec4(mix(min(v_col.rgb, vec3(1.0)), tint.rgb, tint.a), a);
    // .g = own palette number in steps of 8/255, .b = 1 for an own palette: blended like the depth, so
    // .b is the share of the pixel that splats with an own palette drew and .g / .b their palette
    frag_depth = vec4(v_dn, (mode.y*8.0+(mode.y>0.0 ? 3.0*v_lit : 0.0))/255.0, mode.y > 0.0 ? 1.0 : 0.0, solid ? a : 0.0);
#endif
#endif
}
@end
// The sun's shadow map keeps one value a texel: the light-space depth of a surface that
// casts, in the encoding of the lighting surface, or CASTER_NONE where nothing casts.
@block caster_value
#define CASTER_NONE 1.0e4
vec4 caster_value(float depth, float material) {
    return vec4(material > .5 ? 2.0 * depth - 1.0 : CASTER_NONE, 0, 0, 1);
}
@end
@fs fs_splat

@include_block body_splat
@end
@fs fs_splat_cast
#define ART_POST 1
#define CASTER 1
@include_block caster_value
@include_block body_splat
@end
@fs fs_splat_post
#define ART_POST 1

@include_block body_splat
@end

@fs fs_layer
#define SOFT_LAYER 1
@include_block body_splat
@end
@fs fs_layer_post
#define SOFT_LAYER 1
#define ART_POST 1
@include_block body_splat
@end
@vs vs_layer
#define SOFT_LAYER 1
@include_block vertex_splat
@end
@vs vs_layer_post
#define SOFT_LAYER 1
#define ART_POST 1
@include_block vertex_splat
@end
@program layer vs_layer fs_layer
@program layer_post vs_layer_post fs_layer_post

@program splat vs_splat fs_splat
@program splat_post vs_splat_post fs_splat_post
@program splat_skin vs_splat_skin fs_splat
@program splat_skin_post vs_splat_skin_post fs_splat_post
@program splat_cast vs_splat_post fs_splat_cast
@program splat_skin_cast vs_splat_skin_post fs_splat_cast

@vs vs_quad
layout(binding=0) uniform vs_quad_params {
    vec4 quad;   // x = 1 if texture storage origin is top-left
};
out vec2 v_uv;
void main() {
    int i = gl_VertexIndex;
    vec2 ndc = vec2((i & 1) != 0 ? 1.0 : -1.0, (i & 2) != 0 ? 1.0 : -1.0);
    gl_Position = vec4(ndc, 0.5, 1.0);
    vec2 uv = ndc * 0.5 + 0.5;
    v_uv = vec2(uv.x, quad.x > 0.5 ? 1.0 - uv.y : uv.y);
}
@end

@vs vs_clear_shadow
void main() {
    int i=gl_VertexIndex;
    gl_Position=vec4((i&1)!=0 ? 1.0 : -1.0, (i&2)!=0 ? 1.0 : -1.0, 0, 1);
}
@end
@fs fs_clear_shadow
@include_block caster_value
layout(location=0) out vec4 empty_caster;
void main() { empty_caster=vec4(CASTER_NONE,0,0,1); }
@end
@program clear_shadow vs_clear_shadow fs_clear_shadow

@fs fs_blit
layout(binding=0) uniform texture2D blit_tex;
layout(binding=0) uniform sampler blit_smp;
@image_sample_type blit_depth unfilterable_float
layout(binding=1) uniform texture2D blit_depth;
@sampler_type blit_dsmp nonfiltering
layout(binding=1) uniform sampler blit_dsmp;
// occluders: things the host drew before the composite (e.g. 2D characters). Inside an
// occluder's rectangle (art pixels, y-up), splat pixels farther than the occluder's depth are
// dropped so the host's drawing shows through; nearer ones cover it.
layout(binding=1) uniform fs_blit_params {
    vec4 occ_rect[32];    // x0, y0, x1, y1 in art pixels (y-up)
    vec4 occ_depth[32];   // x = normalised depth of the occluder's foot
    vec4 occ_info;        // x = count, y = art height, z = 1 if storage origin is top-left, w = samples height
    vec4 blit_opts;       // x = 1: the copy covers what is behind it whatever the target's alpha
};
in vec2 v_uv;
out vec4 frag_color;
void main() {
    vec4 c = texture(sampler2D(blit_tex, blit_smp), v_uv);
    int n = int(occ_info.x);
    if (n > 0 && c.a > 0.0) {
        vec2 art = vec2(textureSize(sampler2D(blit_tex, blit_smp), 0));
        // art pixel under this fragment, y-up
        vec2 a = vec2(v_uv.x, occ_info.z > 0.5 ? 1.0 - v_uv.y : v_uv.y) * art;
        ivec2 ap = ivec2(floor(a));
        float d = 1.0;
        for (int j = 0; j < 4; j++) {
            ivec2 q = ap * 2 + ivec2(j & 1, j >> 1);
            q.y = occ_info.z > 0.5 ? int(occ_info.w) - 1 - q.y : q.y;
            d = min(d, texelFetch(sampler2D(blit_depth, blit_dsmp), q, 0).r);
        }
        for (int i = 0; i < 32; i++) {
            if (i >= n) break;
            vec4 r = occ_rect[i];
            if (a.x >= r.x && a.x < r.z && a.y >= r.y && a.y < r.w) {
                float od = occ_depth[i].x;
                if (d > od) discard;
            }
        }
    }
    frag_color = blit_opts.x > 0.5 ? vec4(c.rgb, 1.0) : c;
}
@end

@program blit vs_quad fs_blit

@fs fs_depth_view
@image_sample_type depth_view_z unfilterable_float
layout(binding=0) uniform texture2D depth_view_z;
@sampler_type depth_view_smp nonfiltering
layout(binding=0) uniform sampler depth_view_smp;
layout(binding=1) uniform fs_depth_view_params {
    vec4 range;   // x = eye distance at hardware depth 0, y = hardware depth per world unit, z = eye distance of the target, w = world span from light to dark
    vec4 bands;   // x = world spacing of the contours
};
in vec2 v_uv;
out vec4 frag_color;
void main() {
    ivec2 size = textureSize(sampler2D(depth_view_z, depth_view_smp), 0);
    vec4 sampleValue = texelFetch(sampler2D(depth_view_z, depth_view_smp), ivec2(v_uv * vec2(size)), 0);
    if (bands.z > 0.5) {
        uint value = floatBitsToUint(bands.y == 3.0 ? sampleValue.a : sampleValue.r);
        if (bands.y == 1.0 || bands.y == 2.0) {
            uvec4 bytes = uvec4(round(sampleValue * 255.0));
            value = bytes.r | (bytes.g<<8) | (bytes.b<<16) | (bytes.a<<24);
        }
        uint pair = value >> uint((int(gl_FragCoord.x) & 1) * 16);
        frag_color = vec4(float(pair & 255u)/255.0, float((pair>>8) & 255u)/255.0, 0.0, 1.0);
        return;
    }
    if (bands.y == 1.0) { frag_color = vec4(vec3(sampleValue.r), 1.0); return; }
    if (bands.y == 2.0) {
        frag_color = vec4(sampleValue.rg, float(sampleValue.b + sampleValue.a > 0.0), 1.0); return;
    }
    if (bands.y == 3.0) {
        // The integer tag and its fractional reference stop occupy separate colour bytes.
        frag_color = vec4(floor(sampleValue.a)/255.0, fract(sampleValue.a), 0.0, 1.0); return;
    }
    float z = sampleValue.r;
    if (z >= 1.0) { frag_color = vec4(0.35, 0.0, 0.0, 1.0); return; }
    float d = z / range.y + range.x;
    float t = clamp((d - range.z) / range.w + 0.5, 0.0, 1.0);
    float g = 0.15 + 0.8 * (1.0 - t);
    if (fract(d / bands.x) < 0.12) g *= 0.55;
    frag_color = vec4(vec3(g), 1.0);
}
@end

@program depth_view vs_quad fs_depth_view

// Ground overlay (splat.h). clip_from_world gives clip x, y and the hardware depth of the art grid's
// pass in z; the marks are not depth-tested by the pipeline (the target has no such depth), so the
// rasterised z is constant.
@vs vs_ground_mask
layout(binding=0) uniform vs_ground_params {
    mat4 clip_from_world;
    vec4 quad;    // mask: world rectangle x0, z0, x1, z1 drawn
    vec4 level;   // mask: x = height of the level drawn
};
out vec3 g_world;
out vec3 g_clip;
void main() {
    int i = gl_VertexIndex;
    vec3 w = vec3((i & 1) != 0 ? quad.z : quad.x, level.x, (i & 2) != 0 ? quad.w : quad.y);
    vec4 c = clip_from_world * vec4(w, 1.0);
    g_world = w;
    g_clip = c.xyz;
    gl_Position = vec4(c.xy / c.w, 0.5, 1.0);
}
@end

@vs vs_ground_rect
layout(binding=0) uniform vs_ground_params {
    mat4 clip_from_world;
    vec4 quad;
    vec4 level;
};
in vec4 r_rect;    // x0, z0, x1, z1
in vec4 r_info;    // y, line width (0 = filled), opacity factor where hidden, turn about the centre (radians)
in vec4 r_color;
out vec3 g_world;  // the point in the rectangle's own frame, before the turn
out vec3 g_clip;
flat out vec4 g_rect;
flat out vec4 g_info;
flat out vec4 g_color;
void main() {
    int i = gl_VertexIndex;
    vec2 p = vec2((i & 1) != 0 ? r_rect.z : r_rect.x, (i & 2) != 0 ? r_rect.w : r_rect.y);
    vec2 o = 0.5 * (r_rect.xy + r_rect.zw), d = p - o;
    float cs = cos(r_info.w), sn = sin(r_info.w);
    vec3 w = vec3(o.x + d.x * cs - d.y * sn, r_info.x, o.y + d.x * sn + d.y * cs);
    vec4 c = clip_from_world * vec4(w, 1.0);
    g_world = vec3(p.x, r_info.x, p.y);
    g_clip = c.xyz;
    g_rect = r_rect;
    g_info = r_info;
    g_color = r_color;
    gl_Position = vec4(c.xy / c.w, 0.5, 1.0);
}
@end

@block ground_depth_inputs
@image_sample_type ground_depth unfilterable_float
layout(binding=0) uniform texture2D ground_depth;
@sampler_type ground_smp nonfiltering
layout(binding=0) uniform sampler ground_smp;
@end

@block ground_seen
layout(binding=1) uniform fs_ground_params {
    vec4 art;     // art grid width, height; z = 1 if storage origin is top-left; w = 1: no depth test
    vec4 depth;   // x = hardware depth a mark may lie behind the scene and still be in front of it
    vec4 style;   // mask: x = inset, y = border width, z = border lighten, w = border alpha
    vec4 grid;    // mask: x = grid width, y = height, z = level drawn, w = opacity factor where hidden
};
// 1 where the mark is in front of the scene. The scene's depth was taken at the centre of each art
// pixel, so the mark's depth is carried there along its own plane first (its slope over a pixel is
// far more than any useful bias).
float ground_seen(vec3 clip) {
    vec2 a = (clip.xy * 0.5 + 0.5) * art.xy;
    vec2 ax = dFdx(a), ay = dFdy(a);
    float zx = dFdx(clip.z), zy = dFdy(clip.z);
    if (art.w > 0.5) return 1.0;
    ivec2 p = ivec2(floor(a));
    if (p.x < 0 || p.y < 0 || p.x >= int(art.x) || p.y >= int(art.y)) return 1.0;
    float det = ax.x * ay.y - ax.y * ay.x;
    vec2 g = det != 0.0 ? vec2(zx * ay.y - ax.y * zy, ax.x * zy - ay.x * zx) / det : vec2(0.0);
    float z = clip.z + dot(g, vec2(p) + 0.5 - a);
    ivec2 q = ivec2(p.x, art.z > 0.5 ? int(art.y) - 1 - p.y : p.y);
    float scene = texelFetch(sampler2D(ground_depth, ground_smp), q, 0).r;
    return z <= scene + depth.x ? 1.0 : 0.0;
}
@end

@fs fs_ground_mask
@include_block ground_depth_inputs
@image_sample_type ground_cells unfilterable_float
layout(binding=1) uniform texture2D ground_cells;
@image_sample_type ground_levels unfilterable_float
layout(binding=2) uniform texture2D ground_levels;
@include_block ground_seen
in vec3 g_world;
in vec3 g_clip;
out vec4 frag_color;
void main() {
    float seen = ground_seen(g_clip);
    vec2 cf = floor(g_world.xz);
    ivec2 cell = ivec2(cf);
    if (cell.x < 0 || cell.y < 0 || cell.x >= int(grid.x) || cell.y >= int(grid.y)) discard;
    if (abs(texelFetch(sampler2D(ground_levels, ground_smp), cell, 0).r * 255.0 - grid.z) > 0.5) discard;
    vec4 c = texelFetch(sampler2D(ground_cells, ground_smp), cell, 0);
    if (c.a <= 0.0) discard;
    vec2 f = g_world.xz - cf;
    float e = min(min(f.x, 1.0 - f.x), min(f.y, 1.0 - f.y)) - style.x;
    if (e < 0.0) discard;
    vec4 col = c;
    if (e < style.y) {
        vec4 b = vec4(mix(c.rgb, vec3(1.0), style.z), style.w);
        float a = b.a + c.a * (1.0 - b.a);
        col = vec4((b.rgb * b.a + c.rgb * c.a * (1.0 - b.a)) / a, a);
    }
    col.a *= mix(grid.w, 1.0, seen);
    frag_color = col;
}
@end

@fs fs_ground_rect
@include_block ground_depth_inputs
@include_block ground_seen
in vec3 g_world;
in vec3 g_clip;
flat in vec4 g_rect;
flat in vec4 g_info;
flat in vec4 g_color;
out vec4 frag_color;
void main() {
    float seen = ground_seen(g_clip);
    float e = min(min(g_world.x - g_rect.x, g_rect.z - g_world.x), min(g_world.z - g_rect.y, g_rect.w - g_world.z));
    if (g_info.y > 0.0 && e > g_info.y) discard;
    frag_color = vec4(g_color.rgb, g_color.a * mix(g_info.z, 1.0, seen));
}
@end

@program ground_mask vs_ground_mask fs_ground_mask
@program ground_rect vs_ground_rect fs_ground_rect

@block warm_palette
// Keep the native luminance choices; add the chroma of a lit sample in small discrete steps.
vec3 lit_palette(vec3 entry,vec3 sampleColor) {
    vec3 d=sampleColor-entry;
    vec3 chroma=d-vec3(dot(d,vec3(.30,.55,.15)));
    return clamp(entry+round(64.0*chroma)/64.0,0.0,1.0);
}
@end
@block body_resolve
@include_block splat_material
layout(binding=1) uniform fs_resolve_params {
    vec4 pal[64];
    vec4 opts;   // x = palette size, y = dither, z = flip (storage origin top-left), w = outline darkening (0 = body-coloured contour)
    vec4 size;   // x, y = art grid size, z, w = samples size
    vec4 phase;  // x, y = ordered-dither phase of art pixel (0,0); z = contour depth step (normalised); w = 1: transparent background
    mat4 camera;
    mat4 lightCamera;
    vec4 reconstruct; // world width per native pixel, camera eye distance, depth radius, live-sun flag
    vec4 shadowGrid;
    vec4 shadowOffset; // static storage offset in UV after an integer-texel pan
    vec4 sunVector;
    vec4 skyTint;
    vec4 scene;   // x, y = Splat_View.user, for splat_user.glsl; z = animation seconds; w = lamp height
    vec4 lightRect;
    vec4 ramps[64];
    vec4 effect; // depth outline, convex ridge, bloom, grade
    vec4 depth_scale; // normalised depth per unit
    vec4 bloom_grid;  // x, y = offset (0..3) of the world-anchored bloom blocks in native pixels
    vec4 own[16]; // own palette k (1..15): x = size, y = dither
    vec4 finish;  // x = quantise steps a channel (0 = off), y = its dither, z = 1: continuous ramp light, w = surface noise
    vec4 grain;   // x = coarse noise period in art pixels, y = 1: bypass 64-colour world palette; z, w = Splat_Post.user, for splat_user.glsl
    // Splat_Look (splat.h), a second finish of the lighting pass chosen by look.x; every value is the consumer's data.
    vec4 look;      // x = 1: on, y = ramps in u_ramps, z = steps a ramp, w = contact shading strength
    vec4 lookLight; // irradiance: x = constant, y = by upward normal, z = direct sun; w = gain of the local lights
    vec4 lookBandA; // irradiance steps 0..3, ascending
    vec4 lookBandB; // x = step 4, y = lowest step a surface takes; local light = lamps * (z + w * albedo)
    vec4 lookInk;   // x = silhouette depth step (world), y = its floor in art pixels, z = crease cosine
    vec4 lookInk2;  // colour factors: x, y = silhouette near and far; z, w = crease near and far
    vec4 lookInk3;  // x, y = world units an art pixel where near turns to far; z, w = lightness and chroma weight of the ramp search
    vec4 lookInk4; // x, y = depth step between two objects (world, and in art pixels), z = art-pixel size below which a figure is a flat silhouette
    vec4 lookFigure; // rgb = colour of a figure's silhouette
    vec4 lookShade; // rgb = balance of surfaces out of the sun
    vec4 lookLit;   // rgb = balance of surfaces in the sun
    vec4 lookTint;  // rgb = tint of the whole picture
    vec4 lookHaze;  // rgb = colour of the distance haze, a = its amount
    vec4 lookHaze2; // x, y = where it starts and how far it runs, in view heights behind the target; z = its steps; w = the least it runs, in world units
    vec4 lookLow;   // rgb = colour of the haze below a level, a = its largest amount
    vec4 lookLow2;  // x = the level (world y), y = steps a world unit below it, z = amount a step
    vec4 lookSkew;  // xyz = irradiance by where the normal points
    vec4 lookWell;  // light wells: xyz = direction across the bands, w = offset
    vec4 lookWell2; // x = period (0 = no wells), y, z = fade of the direct light from a band's middle, w = direct light outside
    vec4 lookWell3; // x = direct light a band adds, y, z = fade of the tint, w = distance of the slit
    vec4 lookWell4; // slit: x, y = fade, z = strength, w = how far along the period it lies
    vec4 lookWellShade; // rgb = tint outside the bands
    vec4 lookWellGlow;  // rgb = tint inside them, w = how much of the wells' tint the water takes
    vec4 lookLampWarm;  // rgb = colour of the look's lamps, w = height above which they light nothing
    vec4 lookLampCool;  // rgb = colour of its lamps of negative reach, w = how many lamps
    vec4 lookLampField; // the lamps of the light field: x = share of its radius a lamp reaches as a point light of the look (0: added as without a look), y = their height
    vec4 lookLamps[24]; // xyz = place, w = reach (negative: cool)
    vec4 lookPattern;   // drawings: x = lightness a step, y = texels a world unit, z, w = art pixels a world unit between which they fade in
    vec4 lookPattern2;  // x = the side of a drawing's square in u_ramps, in texels
    vec4 lookFinish;    // x = 1: a lone pixel takes the colour of its four neighbours, y = halo of the emitters, w = depth of the scattering air
    vec4 lookScatter;   // rgb = light the wells scatter in the air, a = the ceiling of that air (world y; 0 = none)
    vec4 lookJoint; // slab floors: x = how much a joint darkens, y = lightness range from slab to slab
    vec4 lookFleck; // rgb = light added to scattered flecks
    vec4 lookWater; // x, z of the shore map's corner, its size in world units, sea level (world y)
    vec4 lookWater2; // x = ramp of the water (< 0: no water)
};
@image_sample_type u_scene unfilterable_float
layout(binding=0) uniform texture2D u_scene;
@image_sample_type u_depth unfilterable_float
layout(binding=1) uniform texture2D u_depth;
@image_sample_type u_native unfilterable_float
layout(binding=2) uniform texture2D u_native;
// own palettes: row k holds palette k (row 0 unused), one colour a texel
@image_sample_type u_pal unfilterable_float
layout(binding=3) uniform texture2D u_pal;
#ifdef ART_POST
layout(binding=4) uniform texture2D u_geometry;
layout(binding=5) uniform texture2D u_half;
layout(binding=6) uniform texture2D u_quarter;
@image_sample_type u_lamps unfilterable_float
layout(binding=7) uniform texture2D u_lamps;
@image_sample_type u_surface unfilterable_float
layout(binding=8) uniform texture2D u_surface;
@image_sample_type u_shadow unfilterable_float
layout(binding=9) uniform texture2D u_shadow;
@image_sample_type u_dynamic_shadow unfilterable_float
layout(binding=13) uniform texture2D u_dynamic_shadow;
layout(binding=10) uniform texture2D u_env;
// Splat_Look ramps: row r (of 64) holds the steps of ramp r, dark to light; alpha 0 = no such step.
// Below them its drawings, one square under the other, in red: 128 = as it is, a unit = a step lighter or darker
@image_sample_type u_ramps unfilterable_float
layout(binding=14) uniform texture2D u_ramps;
// Splat_Look shore map: r = distance to the shore in 1/32 world units, g > .5 = no water here
@image_sample_type u_water unfilterable_float
layout(binding=15) uniform texture2D u_water;
#endif
#ifdef SOFT_LAYER
@image_sample_type u_layer unfilterable_float
layout(binding=11) uniform texture2D u_layer;
#ifndef ART_POST
@image_sample_type u_sample_layer unfilterable_float
layout(binding=12) uniform texture2D u_sample_layer;
#else
@image_sample_type u_layer_surface unfilterable_float
layout(binding=12) uniform texture2D u_layer_surface;
#endif
#endif
@sampler_type u_smp nonfiltering
layout(binding=0) uniform sampler u_smp;
in vec2 v_uv;
out vec4 frag_color;

@include_block warm_palette
// colour i of palette k (0 = the scene's)
vec3 pixelMapped(int k, int i) {
    if (k == 0) return pal[i].rgb;
    return texelFetch(sampler2D(u_pal, u_smp), ivec2(i, k), 0).rgb;
}
int pixelNearest(vec3 c, bool solid, int k) {
    int n = int(k == 0 ? opts.x : own[k].x);
    int best = solid && n > 1 ? 1 : 0;
    float bd = 1e9;
    for (int i = 0; i < 64; i++) {
        if (i >= n) break;
        if (solid && i == 0 && n > 1) continue;
        vec3 df = c - pixelMapped(k, i);
        float d = dot(df * df, vec3(0.30, 0.55, 0.15));
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}
#ifdef ART_POST
// World-space value noise from the Noxe pixel engine materials (MIT).
float grainHash(vec3 p){ p=fract(p*.3183099+.1); p*=17.0; return fract(p.x*p.y*p.z*(p.x+p.y+p.z)); }
float grainNoise(vec3 x){
    vec3 i=floor(x),f=fract(x); f=f*f*(3.0-2.0*f);
    return mix(mix(mix(grainHash(i),grainHash(i+vec3(1,0,0)),f.x),mix(grainHash(i+vec3(0,1,0)),grainHash(i+vec3(1,1,0)),f.x),f.y),
               mix(mix(grainHash(i+vec3(0,0,1)),grainHash(i+vec3(1,0,1)),f.x),mix(grainHash(i+vec3(0,1,1)),grainHash(i+vec3(1,1,1)),f.x),f.y),f.z);
}
// A host port of KIT.light.glsl (Ink Studio, MIT). The ramp contains actual
// world palette indices. Receivers and casters use the same light-space view.
float sunLevel(vec3 n,float visibility){
    float daylight=sunVector.w;
    return .13+.23*(.5+.5*n.y)+.69*daylight*visibility*max(dot(n,sunVector.xyz),0.0);
}
vec3 fragmentLamps(vec3 world,vec3 normal){
    ivec2 cell=ivec2(floor(world.xz))-ivec2(lightRect.xy);
    if(any(lessThan(cell,ivec2(0))) || any(greaterThanEqual(cell,ivec2(lightRect.zw)))) return vec3(0);
    int width=textureSize(sampler2D(u_lamps,u_smp),0).x;
    int header=1+cell.y*int(lightRect.z)+cell.x;
    vec3 span=texelFetch(sampler2D(u_lamps,u_smp),ivec2(header%width,header/width),0).xyz;
    if(span.z>0.0 && world.y<span.z-.04) return vec3(0);
    vec3 energy=vec3(0);
    for(int i=0;i<int(span.y);i++){
        int id=int(span.x)+i;
        vec4 lamp=texelFetch(sampler2D(u_lamps,u_smp),ivec2(id%width,id/width),0);
        vec4 profile=vec4(lamp.w,scene.w,.025,1.0);
        if(lamp.w<0.0){
            int p=int(-lamp.w);
            profile=texelFetch(sampler2D(u_lamps,u_smp),ivec2(p%width,p/width),0);
        }
        vec3 delta=vec3(lamp.x,profile.y+span.z,lamp.y)-world;
        float dist=length(delta);
        float fade=max(0.0,1.0-dist/lamp.z);
        float flicker=profile.w*(1.0+profile.z*sin(5.0*(scene.z+dot(floor(lamp.xy),vec2(1.7,2.1)))));
        int rgb=int(profile.x);
        vec3 lampColor=vec3(rgb>>16,(rgb>>8)&255,rgb&255)/255.0;
        energy+=lampColor*fade*fade*(.20+1.15*max(dot(normal,delta/max(.01,dist)),0.0))*flicker;
    }
    return energy;
}
// Fine painted values use material IDs [.5, 1). At 1 the ordinary palette applies.
float paintedWeight(float material) {
    return material >= SPLAT_MATERIAL_PAINTED_MIN && material < SPLAT_MATERIAL_PLAIN ? 2.0*(1.0-material) : 0.0;
}
vec3 reconstructWorld(ivec2 pixel, float surfZ, mat3 toWorld) {
    vec3 eye = vec3((vec2(pixel)+.5-size.xy*.5)*reconstruct.x-camera[3].xy,
                    -reconstruct.y+-surfZ*reconstruct.z-camera[3].z);
    return toWorld * eye;
}
vec4 sampleEnvField(vec2 xz) {
    ivec2 ext = textureSize(sampler2D(u_env, u_smp), 0);
    if (ext.x <= 1 || ext.y <= 1) return vec4(0.0);
    vec2 f = xz - 0.5;
    ivec2 i0 = clamp(ivec2(floor(f)), ivec2(0), ext - 1);
    ivec2 i1 = min(i0 + 1, ext - 1);
    vec2 t = clamp(f - vec2(i0), 0.0, 1.0);
    vec4 c00 = texelFetch(sampler2D(u_env, u_smp), ivec2(i0.x, i0.y), 0);
    vec4 c10 = texelFetch(sampler2D(u_env, u_smp), ivec2(i1.x, i0.y), 0);
    vec4 c01 = texelFetch(sampler2D(u_env, u_smp), ivec2(i0.x, i1.y), 0);
    vec4 c11 = texelFetch(sampler2D(u_env, u_smp), ivec2(i1.x, i1.y), 0);
    return mix(mix(c00, c10, t.x), mix(c01, c11, t.x), t.y);
}
// What the lighting pass knows about the pixel it lights, for the hooks of splat_user.glsl.
struct SplatLitPixel {
    float material;  // class as the geometry pass wrote it
    vec3 world;      // position
    vec3 normal;     // in the world
    float ndotl;     // normal . sun direction
    float daylight;  // 0 night .. 1 day
    float sunShare;  // share of the sun that reaches it past cast and cloud shadow
    vec3 lamps;      // energy of the local lights
    float lampLevel; // its largest channel
};
@include_block splat_user_resolve
// Share of the sun that reaches a surface past the cast shadows (1 without a shadow map).
float castVisibility(vec3 world,vec3 n){
    float shadow=1.0;
    if(shadowGrid.w>0.0){ // texel size is zero when this frame has no shadow map
        vec3 l=(lightCamera*vec4(world,1)).xyz;
        vec2 uv=.5+l.xy*shadowGrid.x;
        if(opts.z>.5) uv.y=1.0-uv.y;
        if(all(greaterThan(uv,vec2(0))) && all(lessThan(uv,vec2(1)))){
            float receiver=(-l.z-shadowGrid.y)*shadowGrid.z;
            // One shadow texel covers a longer stretch of surface at grazing incidence.
            float cosine=clamp(dot(n,sunVector.xyz),.12,1.0);
            float slope=sqrt(1.0-cosine*cosine)/cosine;
            float bias=.00018+(.045+.0006*reconstruct.z+1.4*slope*shadowGrid.w/shadowGrid.x)*shadowGrid.z;
            for(int j=0;j<4;j++){
                vec2 d=vec2(float(j&1)-.5,float(j>>1)-.5)*shadowGrid.w;
                float caster=min(textureLod(sampler2D(u_shadow,u_smp),fract(clamp(uv+d,vec2(.5*shadowGrid.w),vec2(1.0-.5*shadowGrid.w))+shadowOffset.xy),0.0).r,
                                 textureLod(sampler2D(u_dynamic_shadow,u_smp),uv+d,0.0).r);
                if(receiver>.5+.5*caster+bias) shadow-=.25;
            }
        }
    }
    return shadow;
}
vec3 daylightColor(vec3 base,int ownPalette,ivec2 pixel,vec4 surface){
    SplatLitPixel lit;
    lit.material=surface.w;
    if(surface.w==SPLAT_MATERIAL_USER_C || surface.w==SPLAT_MATERIAL_USER_D) surface.w=SPLAT_MATERIAL_PLAIN;
    if(surface.w<SPLAT_MATERIAL_PAINTED_MIN || surface.w>SPLAT_MATERIAL_USER_D) return base;
    mat3 toWorld=transpose(mat3(camera));
    vec3 world=reconstructWorld(pixel, surface.z, toWorld);
    vec3 n=normalize(toWorld*vec3(surface.xy,sqrt(max(0.0,1.0-dot(surface.xy,surface.xy)))));
    float shadow=castVisibility(world,n);
    float sunShare=splat_user_sun_share(world,shadow);
    vec3 lamps=fragmentLamps(world,n);
    float lampLevel=max(lamps.r,max(lamps.g,lamps.b));
    float daylight=sunVector.w;
    float ndotl=dot(n,sunVector.xyz);
    lit.world=world; lit.normal=n; lit.ndotl=ndotl; lit.daylight=daylight;
    lit.sunShare=sunShare; lit.lamps=lamps; lit.lampLevel=lampLevel;
    float level=splat_user_light_level(lit,sunLevel(n,sunShare)+lampLevel*.63);
    vec3 col;
    if (grain.y > 0.5) {
        col = base * (.67 + .53 * level);
    } else {
        // Authored materials name their ramp; older geometry starts at its nearest base colour.
        int mat=surface.w>=SPLAT_MATERIAL_RAMP_FIRST ? int(floor(surface.w))-2 : pixelNearest(base,false,0);
        vec4 row=ramps[clamp(mat,0,63)];
        vec3 ramp=row.xyz;
        // Captured delta mode: the reference sun is calibrated to the middle stop.
        // Static v2 dabs carry their reference stop in the fractional part of the tag.
        float packedStop=fract(surface.w)*8.0;
        float stop=packedStop>.5 ? packedStop-1.0 : row.w;
        if(surface.w>=SPLAT_MATERIAL_RAMP_FIRST) level+=(stop-1.0)/3.0;
        int stepIndex=int(clamp(floor(level*3.0),0.0,2.0));
        if(finish.z>.5){
            // Each stop is centred on its band, so the blend passes through the stepped colours.
            float stops=clamp(level*3.0-.5,0.0,2.0);
            int low=int(floor(stops));
            if(ownPalette==0) col=mix(pixelMapped(0,int(ramp[low]+.5)),pixelMapped(0,int(ramp[min(low+1,2)]+.5)),fract(stops));
            else col=base*(.67+.53*level);
        }
        else if(ownPalette==0) col=pixelMapped(0,int(ramp[stepIndex]+.5));
        else col=pixelMapped(ownPalette,pixelNearest(base*(.67+.53*level),false,ownPalette));
        float painted=paintedWeight(surface.w);
        col=mix(col,base*(.67+.53*level),painted);
    }

    float sheen=0.0;
    if(!splat_user_surface(lit,col,sheen) && finish.w>0.0){
        // A power-of-two scale keeps the pattern fixed to the world between zoom octaves.
        float scale=grain.x>0.0 ? exp2(floor(log2(.5/(reconstruct.x*grain.x))+.5)) : 1.0;
        col*=1.0+(.6*grainNoise(world*2.0*scale)+.4*grainNoise(world*5.8*scale+7.3)-.5)*finish.w;
    }
    splat_user_cover(lit,col);
    if(splat_user_grade(lit,sheen,col)) return col;
    col=mix(col,skyTint.rgb,skyTint.a*(1.0-min(lampLevel,1.0)));
    return col+min(lamps,vec3(1.4))*(.13+.38*col);
}
#endif
// own palette of a samples texel of the depth target (0 = the scene's): see fs_splat
int ownOf(vec4 d) { return d.b > 0.5 ? int(d.g / d.b * (255.0 / 8.0) + 0.5) : 0; }
// y-up pixel coordinate -> storage texel coordinate
ivec2 stor(ivec2 p, float h) { return ivec2(p.x, opts.z > 0.5 ? int(h) - 1 - p.y : p.y); }
ivec2 clampS(ivec2 p) { return clamp(p, ivec2(0), ivec2(size.zw) - 1); }
float pixelDepth(ivec2 p) {
    ivec2 q = p * 2; float d = 1.0;
    for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++)
        d = min(d, texelFetch(sampler2D(u_depth, u_smp), stor(clampS(q + ivec2(x, y)), size.w), 0).r);
    return d;
}
float bayer(int i) {
    // 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5
    int t[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
    return float(t[i]);
}
#ifdef ART_POST
// The look (Splat_Look): the art grid's own picture lit in a few irradiance steps, inked where it
// stands before a depth step or folds, held to the ramp of its material, then tinted, lit by the
// local lights and hazed. It reads the art grid only; the 2x samples and the translucent layer
// take no part in it.
vec3 lookToLinear(vec3 c){ return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(.04045,c)); }
vec3 lookToSrgb(vec3 c){ c=max(c,vec3(0.0)); return mix(12.92*c,1.055*pow(c,vec3(1.0/2.4))-.055,step(.0031308,c)); }
vec3 lookLab(vec3 c){ // linear RGB to OKLab
    vec3 lms=pow(max(vec3(.4122214708*c.r+.5363325363*c.g+.0514459929*c.b,
                          .2119034982*c.r+.6806995451*c.g+.1073969566*c.b,
                          .0883024619*c.r+.2817188376*c.g+.6299787005*c.b),vec3(0.0)),vec3(1.0/3.0));
    return vec3(.2104542553*lms.x+.7936177850*lms.y-.0040720468*lms.z,
                1.9779984951*lms.x-2.4285922050*lms.y+.4505937099*lms.z,
                .0259040371*lms.x+.7827717662*lms.y-.8086757660*lms.z);
}
// the step of ramp `ramp` nearest a linear colour
vec3 lookRampStep(int ramp,vec3 lin){
    vec3 at=lookLab(lin),best=lin;
    float nearest=1e9;
    for(int k=0;k<8;k++){
        if(float(k)>=look.z) break;
        vec4 entry=texelFetch(sampler2D(u_ramps,u_smp),ivec2(k,ramp),0);
        if(entry.a<.5) continue;
        vec3 colour=lookToLinear(entry.rgb);
        vec3 d=at-lookLab(colour);
        float score=lookInk3.z*d.x*d.x+lookInk3.w*(d.y*d.y+d.z*d.z);
        if(score<nearest){ nearest=score; best=colour; }
    }
    return best;
}
// how far step `k` of ramp `ramp` lies from an OKLab colour; 1e9 where the ramp has no such step
float lookStepScore(vec3 at,int k,int ramp){
    vec4 entry=texelFetch(sampler2D(u_ramps,u_smp),ivec2(k,ramp),0);
    if(float(k)>=look.z || entry.a<.5) return 1e9;
    vec3 d=at-lookLab(lookToLinear(entry.rgb));
    return lookInk3.z*d.x*d.x+lookInk3.w*(d.y*d.y+d.z*d.z);
}
// The ramp that holds the step nearest a linear colour, among all the ramps; -1 without ramps.
// The eight steps are written out rather than looped over: with a loop nested in the loop over
// the ramps, Metal compiles the rest of this shader differently, and the picture without a look
// moves by a palette step on a few dithered pixels.
int lookNearestRamp(vec3 lin){
    vec3 at=lookLab(lin);
    int best=-1;
    float nearest=1e9;
    for(int r=0;r<64;r++){
        if(float(r)>=look.y) break;
        float score=min(min(min(lookStepScore(at,0,r),lookStepScore(at,1,r)),min(lookStepScore(at,2,r),lookStepScore(at,3,r))),
                        min(min(lookStepScore(at,4,r),lookStepScore(at,5,r)),min(lookStepScore(at,6,r),lookStepScore(at,7,r))));
        if(score<nearest){ nearest=score; best=r; }
    }
    return best;
}
float lookHash(vec2 p){
    vec3 t=fract(vec3(p.xyx)*vec3(.1031,.103,.0973));
    t+=dot(t,t.yzx+33.33);
    return fract((t.x+t.y)*t.z);
}
float lookNoise(vec2 p){
    vec2 a=floor(p),f=fract(p);f=f*f*(3.0-2.0*f);
    return mix(mix(lookHash(a),lookHash(a+vec2(1,0)),f.x),mix(lookHash(a+vec2(0,1)),lookHash(a+vec2(1,1)),f.x),f.y);
}
// the tint of the light wells at a point: lookWellShade outside the bands, lookWellGlow inside
vec3 lookWellTint(vec3 world){
    if(lookWell2.x<=0.0) return vec3(1.0);
    float along=mod(dot(world,lookWell.xyz)+lookWell.w,lookWell2.x)-.5*lookWell2.x,off=abs(along);
    float beam=1.0-smoothstep(lookWell3.y,lookWell3.z,off);
    float slit=(1.0-smoothstep(lookWell4.x,lookWell4.y,abs(off-lookWell3.w)))*step(lookWell4.w,along);
    return mix(lookWellShade.rgb,lookWellGlow.rgb,clamp(beam+lookWell4.z*slit,0.0,1.0));
}
// world distance to the nearest shore, at most 8
float lookShore(vec2 ground){
    vec2 uv=(ground-lookWater.xy)/lookWater.z;
    if(any(lessThan(uv,vec2(0.0))) || any(greaterThan(uv,vec2(1.0)))) return 8.0;
    ivec2 ext=textureSize(sampler2D(u_water,u_smp),0);
    vec2 at=uv*vec2(ext)-.5;
    ivec2 a=ivec2(floor(at));
    vec2 f=at-vec2(a);
    ivec2 lo=clamp(a,ivec2(0),ext-1),hi=clamp(a+1,ivec2(0),ext-1);
    float d=mix(mix(texelFetch(sampler2D(u_water,u_smp),lo,0).r,texelFetch(sampler2D(u_water,u_smp),ivec2(hi.x,lo.y),0).r,f.x),
                mix(texelFetch(sampler2D(u_water,u_smp),ivec2(lo.x,hi.y),0).r,texelFetch(sampler2D(u_water,u_smp),hi,0).r,f.x),f.y);
    return d*(255.0/32.0);
}
bool lookDry(vec2 ground){
    vec2 uv=(ground-lookWater.xy)/lookWater.z;
    if(any(lessThan(uv,vec2(0.0))) || any(greaterThan(uv,vec2(1.0)))) return false;
    ivec2 ext=textureSize(sampler2D(u_water,u_smp),0);
    return texelFetch(sampler2D(u_water,u_smp),clamp(ivec2(uv*vec2(ext)),ivec2(0),ext-1),0).g>.5;
}
// The step of the water ramp at a point of the surface (after world-kit rig/src/water.ts): deeper
// water darker, lighter towards a shore, a bright edge under a near bank, drifting patches and
// short ripples that keep their size on the screen. R and V are the screen's right and the
// direction to the eye, in the world.
int lookWaterStep(vec2 p,float unit,vec3 R,vec3 V){
    float t=floor(scene.z*8.0)/8.0;
    float d=lookShore(p);
    vec2 g=vec2(lookShore(p+vec2(.25,0))-lookShore(p-vec2(.25,0)),lookShore(p+vec2(0,.25))-lookShore(p-vec2(0,.25)));
    float farBank=dot(g,V.xz);
    float a=lookNoise(p*.33+vec2(t*.055,0.0))*.71+lookNoise(p*.73-vec2(0.0,t*.041))*.29;
    float depth=d+(a-.5)*.44;
    int k=depth<.2?3:depth<1.12?2:depth<3.4?1:0;
    if(farBank>.05&&depth<1.45)k=0;
    if(farBank<-.07&&d<.19)k=4;
    if(a>.66&&k==0)k=1;
    vec2 s=vec2(dot(p,R.xz),dot(p,normalize(V.xz)));
    vec2 cell=floor((s+vec2(.17*t,0.0))/max(vec2(.61,.136),vec2(3.5,1.0)*unit));
    float ripple=lookHash(cell),blink=step(.52,fract(ripple*7.0+t*.36));
    if(ripple>.979&&blink>.5)k=2;
    if(ripple>.996)k=3;
    return k;
}
float lookDepth(vec4 geometry){ return dot(geometry.ba,vec2(256.0,1.0))*(255.0/65535.0)/depth_scale.x; } // world units
// What a pixel is to the look.
const int LOOK_OTHER=0;  // not the look's: a splat, an unlit class, open background; keeps its own colour
const int LOOK_FACE=1;   // a face in a step of its ramp
const int LOOK_INKED=2;  // a face on a silhouette or a crease
const int LOOK_WATER=3;
const int LOOK_GLOW=4;   // an emitter
struct LookPoint { vec3 world; vec3 n; vec3 albedo; float slab; float behind; int kind; };
// The first half of the look: the pixel lit in steps, inked and held to its ramp (linear), or the
// water's step, or its own colour. `at` is what the second half needs to know of the surface.
vec4 lookInked(ivec2 fp,ivec2 p,out LookPoint at){
    vec4 native=texelFetch(sampler2D(u_native,u_smp),fp,0);
    vec4 surface=texelFetch(sampler2D(u_surface,u_smp),fp,0);
    vec4 center=texelFetch(sampler2D(u_geometry,u_smp),fp,0);
    mat3 toWorld=transpose(mat3(camera));
    bool open=native.a<.5, solid=!open && center.b+center.a>0.0;
    vec3 world=reconstructWorld(p,surface.z,toWorld);
    at=LookPoint(world,vec3(0.0,1.0,0.0),vec3(0.0),0.0,surface.z,LOOK_OTHER);
    if(lookWater2.x>=0.0 && (open || (solid && world.y<lookWater.w))){
        // nothing stands above the sea here: the water surface, where the view meets it
        vec3 V=toWorld[2]*sign(toWorld[2].y);
        vec3 from=reconstructWorld(p,0.0,toWorld);
        vec3 hit=from+V*((lookWater.w-from.y)/V.y);
        if(!lookDry(hit.xz)){
            int k=lookWaterStep(hit.xz,reconstruct.x,toWorld[0],V);
            at.world=hit; at.kind=LOOK_WATER;
            return vec4(lookToLinear(texelFetch(sampler2D(u_ramps,u_smp),ivec2(k,int(lookWater2.x+.5)),0).rgb),1.0);
        }
    }
    if(open) return vec4(lookToLinear(native.rgb),phase.w>.5 ? 0.0 : 1.0);
    if(solid && surface.w>SPLAT_MATERIAL_USER_D){ at.kind=LOOK_GLOW; return vec4(lookToLinear(native.rgb),1.0); }
    // No geometric surface (a splat) or a class left unlit: its own colour.
    if(!solid || surface.w<SPLAT_MATERIAL_PAINTED_MIN) return vec4(lookToLinear(native.rgb),1.0);
    vec3 nv=vec3(surface.xy,sqrt(max(0.0,1.0-dot(surface.xy,surface.xy))));
    vec3 n=normalize(toWorld*nv);
    float sunShare=splat_user_sun_share(world,castVisibility(world,n));
    // light wells: how far from the middle of its band this point lies
    if(lookWell2.x>0.0){
        float off=abs(mod(dot(world,lookWell.xyz)+lookWell.w,lookWell2.x)-.5*lookWell2.x);
        sunShare*=lookWell2.w+lookWell3.x*(1.0-smoothstep(lookWell2.y,lookWell2.z,off));
    }
    float direct=sunVector.w*sunShare*max(dot(n,sunVector.xyz),0.0);
    float irradiance=lookLight.x+lookLight.y*max(n.y,0.0)+dot(n,lookSkew.xyz)+lookLight.z*direct;
    float unit=reconstruct.x; // world units an art pixel
    // the material's row of the ramps, its parameters, and its drawing on the surface colour
    int ramp=-1;
    vec4 params=vec4(0.0);
    if(surface.w>=SPLAT_MATERIAL_RAMP_FIRST && surface.w<SPLAT_MATERIAL_RAMP_FIRST+look.y){
        ramp=int(floor(surface.w))-2;
        if(look.z<7.5) params=floor(texelFetch(sampler2D(u_ramps,u_smp),ivec2(7,ramp),0)*255.0+.5);
    }
    float drawn=0.0;
    if(params.g>0.5 && params.b>0.5){
        // on the face the normal looks out of most squarely: the ground plane, or a wall's length and height
        vec2 q=abs(n.y)>.72 ? world.xz : vec2(abs(n.x)>.72 ? world.z : world.x,world.y);
        ivec2 texel=ivec2(mod(floor(q*lookPattern.y),params.b))+ivec2(0,64+int(lookPattern2.x+.5)*(int(params.g+.5)-1));
        drawn=texelFetch(sampler2D(u_ramps,u_smp),texel,0).r*255.0-128.0;
    }
    float level=lookBandA.x;
    if(irradiance>.5*(lookBandA.x+lookBandA.y)) level=lookBandA.y;
    if(irradiance>.5*(lookBandA.y+lookBandA.z)) level=lookBandA.z;
    if(irradiance>.5*(lookBandA.z+lookBandA.w)) level=lookBandA.w;
    if(irradiance>.5*(lookBandA.w+lookBandB.x)) level=lookBandB.x;
    level=max(level,lookBandB.y);
    vec3 albedo=lookToLinear(native.rgb)*max(.28,1.0+drawn*lookPattern.x*smoothstep(lookPattern.z,lookPattern.w,1.0/unit));
    // a class the consumer names takes the ramp nearest its own colour, with no drawing and no slabs
    if(ramp<0 && splat_user_look_nearest_ramp(surface.w)) ramp=lookNearestRamp(albedo);
    vec3 lin=albedo*level*mix(lookShade.rgb,lookLit.rgb,clamp(direct,0.0,1.0));

    float z=lookDepth(center);
    int id=int(round(native.a*255.0))-128;
    float edge=max(lookInk.x,lookInk.y*unit);
    float reach=clamp(.52/unit,1.0,6.0);
    int kind=0;
    float contact=0.0;
    for(int i=0;i<4;i++){
        // left, up, down, right on the screen; storage rows run the other way where the origin is top-left
        vec2 delta=i==0?vec2(-1,0):i==1?vec2(0,1):i==2?vec2(0,-1):vec2(1,0);
        vec2 stored=vec2(delta.x,opts.z>.5?-delta.y:delta.y);
        ivec2 q=clamp(fp+ivec2(stored),ivec2(0),ivec2(size.xy)-1);
        vec4 otherGeom=texelFetch(sampler2D(u_geometry,u_smp),q,0);
        vec4 otherNative=texelFetch(sampler2D(u_native,u_smp),q,0);
        if(otherGeom.b+otherGeom.a==0.0){
            // open background behind this pixel is a silhouette; a splat is left to its own contour
            if(otherNative.a<.5 && id!=0) kind=2;
        } else {
            float dz=lookDepth(otherGeom)-z;
            vec2 xy=otherGeom.rg*2.0-1.0;
            float normalDot=dot(nv,vec3(xy,sqrt(max(0.0,1.0-dot(xy,xy)))));
            if(id==127){
                if(dz>edge) kind=2;
                else if(kind==0 && i<2 && abs(dz)<edge && normalDot<lookInk.z) kind=1;
            } else if(id!=0){
                int other=int(round(otherNative.a*255.0))-128;
                if(dz>edge || (other!=id && dz>max(lookInk4.x,unit*lookInk4.y))) kind=2;
                else if(kind==0 && i<2 && other==id && id!=126 && abs(dz)<edge && normalDot<lookInk.z) kind=1;
            }
        }
        if(look.w>0.0){
            ivec2 f=clamp(fp+ivec2(stored*reach),ivec2(0),ivec2(size.xy)-1);
            vec4 reached=texelFetch(sampler2D(u_geometry,u_smp),f,0);
            if(reached.b+reached.a>0.0){
                vec3 ray=vec3(delta*reach*unit,z-lookDepth(reached));
                contact+=max(0.0,dot(nv,normalize(ray))-.28)*(1.0-smoothstep(.6,3.9,length(ray)));
            }
        }
    }
    if(id==126 && kind==2 && unit<lookInk4.z){
        at=LookPoint(world,n,albedo,params.r,surface.z,LOOK_INKED);
        return vec4(lookToLinear(lookFigure.rgb),1.0);
    }
    lin*=1.0-min(.49,contact*look.w);
    float coarse=smoothstep(lookInk3.x,lookInk3.y,unit);
    if(kind==2) lin*=mix(lookInk2.x,lookInk2.y,coarse);
    else if(kind==1) lin*=mix(lookInk2.z,lookInk2.w,coarse);
    if(ramp>=0) lin=lookRampStep(ramp,lin);
    at=LookPoint(world,n,albedo,params.r,surface.z,kind==0 ? LOOK_FACE : LOOK_INKED);
    return vec4(lin,1.0);
}
// The lamps of the light field (splat_set_lights) as point lights of the look: each lamp the
// pixel's cell lists stands at the height lookLampField.y, reaches its radius times
// lookLampField.x and has the look's warm colour, or the cool one where it is bluer than red.
vec3 lookFieldLamps(vec3 world,vec3 normal){
    ivec2 cell=ivec2(floor(world.xz))-ivec2(lightRect.xy);
    if(any(lessThan(cell,ivec2(0))) || any(greaterThanEqual(cell,ivec2(lightRect.zw)))) return vec3(0);
    int width=textureSize(sampler2D(u_lamps,u_smp),0).x;
    int header=1+cell.y*int(lightRect.z)+cell.x;
    vec3 span=texelFetch(sampler2D(u_lamps,u_smp),ivec2(header%width,header/width),0).xyz;
    if(span.z>0.0 && world.y<span.z-.04) return vec3(0);
    vec3 energy=vec3(0);
    for(int i=0;i<int(span.y);i++){
        int id=int(span.x)+i;
        vec4 lamp=texelFetch(sampler2D(u_lamps,u_smp),ivec2(id%width,id/width),0);
        float colour=lamp.w,gain=1.0;
        if(lamp.w<0.0){
            int p=int(-lamp.w);
            vec4 profile=texelFetch(sampler2D(u_lamps,u_smp),ivec2(p%width,p/width),0);
            colour=profile.x; gain=profile.w;
        }
        vec3 D=vec3(lamp.x,lookLampField.y+span.z,lamp.y)-world;
        float reach=lamp.z*lookLampField.x;
        if(dot(D,D)>=reach*reach) continue;
        float dist=length(D),strength=1.0-dist/reach;
        int rgb=int(colour);
        energy+=((rgb&255)>(rgb>>16)?lookLampCool.rgb:lookLampWarm.rgb)*gain*strength*strength*(.19+.81*max(0.0,dot(normal,D)/max(.02,dist)));
    }
    return energy;
}
// The look, both halves: the inked pixel, a lone pixel taken into its surroundings, then the tint
// of the light wells, slab joints, the local lights and their halo, and the haze.
vec4 lookPixel(ivec2 fp,ivec2 p){
    LookPoint at,unused;
    vec4 inked=lookInked(fp,p,at);
    if(at.kind==LOOK_OTHER) return vec4(lookToSrgb(inked.rgb),inked.a);
    vec3 lin=inked.rgb;
    ivec2 up=ivec2(0,opts.z>.5?-1:1),last=ivec2(size.xy)-1;
    if(at.kind==LOOK_FACE && lookFinish.x>.5 && all(greaterThan(fp,ivec2(0))) && all(lessThan(fp,last))){
        // a pixel alone among four alike takes their colour
        vec3 a=lookInked(fp+ivec2(1,0),p+ivec2(1,0),unused).rgb,b=lookInked(fp-ivec2(1,0),p-ivec2(1,0),unused).rgb;
        if(a==b && a!=lin){
            vec3 c=lookInked(fp+up,p+ivec2(0,1),unused).rgb,d=lookInked(fp-up,p-ivec2(0,1),unused).rgb;
            if(b==c && c==d) lin=a;
        }
    }
    vec3 world=at.world,n=at.n;
    float unit=reconstruct.x;
    mat3 toWorld=transpose(mat3(camera));
    vec3 V=toWorld[2]*sign(toWorld[2].y);
    bool water=at.kind==LOOK_WATER,glow=at.kind==LOOK_GLOW;
    if(!glow) lin*=lookTint.rgb*(water ? mix(vec3(1.0),lookWellTint(world),lookWellGlow.w) : lookWellTint(world));
    ivec2 dp=p+ivec2(phase.xy);
    float threshold=(bayer((dp.x&3)+((dp.y&3)<<2))+.5)/16.0;
    if(!water){
        if(at.slab>0.0){
            // joints between slabs, one art pixel wide whatever the zoom, and flecks on the slabs
            vec2 ground=world.xz;
            vec2 seam=abs(fract(ground/at.slab+.5)-.5)*at.slab;
            vec3 R=toWorld[0],U=toWorld[1];
            vec2 stride=unit*(abs(R.xz)+abs(U.xz-U.y*V.xz/V.y));
            float joint=1.0-step(.36,min(seam.x/stride.x,seam.y/stride.y));
            float wide=smoothstep(3.4,10.0,1.0/unit);
            float fleck=lookNoise(floor(ground*3.1)*.29);
            lin*=1.0-.5*lookJoint.y+lookJoint.y*lookHash(floor(ground/at.slab))-lookJoint.x*joint*wide*step(.23,fleck);
            lin+=lookFleck.rgb*step(.82,fleck)*wide;
        }
        if(!glow){
            if(lookLampField.x<=0.0) lin+=fragmentLamps(world,n)*lookLight.w*(lookBandB.z+lookBandB.w*at.albedo);
            if(world.y<lookLampWarm.w){
                vec3 lamps=lookLampField.x>0.0 ? lookFieldLamps(world,n) : vec3(0.0);
                for(int j=0;j<24;j++){
                    if(float(j)>=lookLampCool.w) break;
                    vec3 D=lookLamps[j].xyz-world;
                    float reach=abs(lookLamps[j].w);
                    if(dot(D,D)>=reach*reach) continue;
                    float dist=length(D),strength=1.0-dist/reach;
                    lamps+=(lookLamps[j].w<0.0?lookLampCool.rgb:lookLampWarm.rgb)*strength*strength*(.19+.81*max(0.0,dot(n,D)/max(.02,dist)));
                }
                lin+=lamps*lookLight.w*(lookBandB.z+lookBandB.w*at.albedo);
            }
        }
        float below=max(0.0,lookLow2.x-world.y);
        lin=mix(lin,lookToLinear(lookLow.rgb),clamp(floor(lookLow2.y*below+threshold)*lookLow2.z,0.0,lookLow.a));
        float height=size.y*unit;
        float behind=clamp((at.behind*reconstruct.z-lookHaze2.x*height)/max(max(lookHaze2.y*height,lookHaze2.w),1e-4),0.0,1.0);
        float steps=max(lookHaze2.z,1.0);
        lin=mix(lin,lookToLinear(lookHaze.rgb),lookHaze.a*floor(behind*steps+threshold)/steps);
    }
    if(lookScatter.a>0.0 && lookWell2.x>0.0){
        // light of the wells scattered in the air between the eye and the surface, below a ceiling
        float across=dot(world,lookWell.xyz)+lookWell.w,travel=dot(V,lookWell.xyz);
        float mist=clamp(lookScatter.a-world.y,0.0,lookFinish.w);
        float ray=mist/V.y,scatter=0.0;
        for(int j=0;j<12;j++){
            float k=(float(j)+threshold)/12.0;
            float off=abs(mod(across+travel*ray*k,lookWell2.x)-.5*lookWell2.x);
            scatter+=(1.0-smoothstep(lookWell3.y,lookWell3.z,off))*(.95-.58*k);
        }
        lin+=lookScatter.rgb*scatter*mist/lookScatter.a/12.0;
    }
    if(lookFinish.y>0.0){
        // halo of the emitters around this pixel
        vec3 halo=vec3(0.0);
        for(int i=0;i<12;i++){
            float angle=float(i)*2.39996;
            ivec2 q=clamp(fp+ivec2(round(vec2(cos(angle),sin(angle))*(1.0+float(i)*.51))),ivec2(0),last);
            vec4 there=texelFetch(sampler2D(u_surface,u_smp),q,0);
            vec4 geometry=texelFetch(sampler2D(u_geometry,u_smp),q,0);
            if(geometry.b+geometry.a>0.0 && there.w>SPLAT_MATERIAL_USER_D)
                halo+=lookToLinear(texelFetch(sampler2D(u_native,u_smp),q,0).rgb)*(1.0-float(i)*.063);
        }
        lin+=halo*lookFinish.y;
    }
    return vec4(lookToSrgb(lin),1.0);
}
#endif
void main() {
    ivec2 fp = ivec2(gl_FragCoord.xy);
    ivec2 p = ivec2(fp.x, opts.z > 0.5 ? int(size.y) - 1 - fp.y : fp.y);
#ifdef ART_POST
    if (look.x > 0.5 && reconstruct.w > 0.5) { frag_color = lookPixel(fp, p); return; }
#endif
    bool bypassPalette = false;
#ifdef ART_POST
    bypassPalette = grain.y > 0.5;
#endif
    // labels number the colours of every palette apart: palette * 64 + colour
    vec3 samples[4]; int labels[4]; int owns[4]; bool solid[4]; float coverage = 0.0;
    vec3 solidSum = vec3(0.0);
    for (int i = 0; i < 4; i++) {
        ivec2 q = stor(clampS(p * 2 + ivec2(i & 1, i >> 1)), size.w);
        samples[i] = texelFetch(sampler2D(u_scene, u_smp), q, 0).rgb;
#if defined(SOFT_LAYER) && !defined(ART_POST)
        vec4 sample_layer = depth_scale.w > 0.5 ? texelFetch(sampler2D(u_sample_layer,u_smp),q,0) : vec4(0);
        samples[i] = floor((sample_layer.rgb + samples[i]*(1.0-sample_layer.a))*255.0+.5)/255.0;
#endif
        vec4 dq = texelFetch(sampler2D(u_depth, u_smp), q, 0);
        solid[i] = dq.r < 0.995;
        owns[i] = ownOf(dq);
        labels[i] = bypassPalette ? (solid[i] ? 0 : -1) : (owns[i] * 64 + pixelNearest(samples[i], solid[i], owns[i]));
        if (solid[i]) { coverage += 0.25; solidSum += samples[i]; }
    }
    // the pixel takes an own palette, and its dither, when at least two of its four samples do
    int k = 0;
    if (!bypassPalette) {
        for (int i = 0; i < 4; i++) {
            if (owns[i] == 0) continue;
            int n = 0;
            for (int j = 0; j < 4; j++) if (owns[j] == owns[i]) n++;
            if (n >= 2) k = owns[i];
        }
    }
    vec3 native = texelFetch(sampler2D(u_native, u_smp), stor(p, size.y), 0).rgb;
#ifdef SOFT_LAYER
    vec4 layer = texelFetch(sampler2D(u_layer, u_smp), fp, 0);
#ifndef ART_POST
    // The reference rounds the composite to RGB8 once before palette voting.
    native = floor((layer.rgb + native * (1.0 - layer.a)) * 255.0 + 0.5) / 255.0;
#endif
#endif
    ivec2 dp = p + ivec2(phase.xy);
    float noise = ((bayer((dp.x & 3) + ((dp.y & 3) << 2)) + 0.5) / 16.0 - 0.5) * (k == 0 ? opts.y : own[k].y);
#ifdef ART_POST
    vec4 surface=texelFetch(sampler2D(u_surface,u_smp),fp,0);
    // x = share of the palette dither this class takes, y = share of the finish dither
    vec2 ditherShare=splat_user_dither(surface.w);
    noise*=ditherShare.x;
#endif
    vec3 c = bypassPalette ? native : pixelMapped(k, pixelNearest(clamp(native + noise, 0.0, 1.0), false, k));
#ifdef ART_POST
    // Keep short ink strokes and the surrounding skin in separate value bands.
    float painted=paintedWeight(surface.w);
    if (!bypassPalette) {
        c=mix(c,native,painted);
    }
#endif
    int best = -1, score = 0;
    if (!bypassPalette) {
        for (int i = 0; i < 4; i++) {
            if (!solid[i]) continue;
            int n = 0;
            for (int j = 0; j < 4; j++) if (solid[j] && labels[j] == labels[i]) n++;
            if (n > score) { best = labels[i]; score = n; }
        }
    } else if (coverage > 0.0) {
        best = 0;
    }
    bool clear = phase.w > 0.5 && best < 0;
    if (best >= 0) {
        bool outer = coverage < 1.0 || max(max(pixelDepth(p - ivec2(1, 0)), pixelDepth(p + ivec2(1, 0))),
            max(pixelDepth(p - ivec2(0, 1)), pixelDepth(p + ivec2(0, 1)))) >= 0.995;
        if (outer) {
            vec3 body = bypassPalette ? (solidSum / (coverage * 4.0)) : pixelMapped(best / 64, best % 64);
            vec3 tone = body * 0.64;
            tone = min(vec3(1.0), tone * max(1.0, 0.12 / max(dot(tone, vec3(0.30, 0.55, 0.15)), 0.001)));
            vec3 edge = mix(body, tone, 0.65);
            edge = mix(edge, pixelMapped(0, 0), opts.w);
            // over a transparent background the contour keeps its own colour instead of fading to palette 0
            c = phase.w > 0.5 ? edge : mix(pixelMapped(0, 0), edge, coverage);
        } else if (opts.w > 0.0) {
            // dark contour where this pixel stands in front of a sharp step back
            float d0 = pixelDepth(p);
            float dn = max(max(pixelDepth(p - ivec2(1, 0)), pixelDepth(p + ivec2(1, 0))),
                           max(pixelDepth(p - ivec2(0, 1)), pixelDepth(p + ivec2(0, 1))));
            if (dn - d0 > phase.z) c = mix(c, pixelMapped(0, 0), opts.w);
        }
    }
    if(k>0) {
        vec4 meta=texelFetch(sampler2D(u_depth,u_smp),stor(clampS(p*2),size.w),0);
        if(meta.b>.5 && meta.g*255.0/meta.b-float(k*8)>1.5) c=lit_palette(c,native);
    }
#ifdef ART_POST
    if(reconstruct.w>.5 && !clear) c=daylightColor(c,k,p,surface);
#ifdef SOFT_LAYER
    if (layer.a > 0.0) {
        vec3 ink = layer.rgb / layer.a;
        vec4 receiver = texelFetch(sampler2D(u_layer_surface,u_smp),fp,0);
        if (reconstruct.w > .5) ink = daylightColor(ink, 0, p, receiver);
        if (receiver.w >= SPLAT_MATERIAL_RAMP_FIRST && receiver.w < SPLAT_MATERIAL_USER_D) {
            // Explicit material inks dither between the two lit surfaces. A global
            // nearest-colour search can introduce a third material at their edge.
            float threshold = (bayer((dp.x & 3) + ((dp.y & 3) << 2)) + .5) / 16.0;
            // Sub-visible tails leave the underlying face unchanged after quantization.
            if (clear || layer.a > .5 + .30 * (threshold - .5)) c = ink;
        } else if (bypassPalette) {
            c = clear ? ink : mix(c, ink, layer.a);
        } else {
            c = pixelMapped(0,pixelNearest(clamp((clear ? ink : mix(c,ink,layer.a)) + noise,0.0,1.0),false,0));
        }
    }
#endif
    vec4 center=texelFetch(sampler2D(u_geometry,u_smp),fp,0);
    if((effect.x>0.0 || effect.y>0.0) && center.b+center.a>0.0) {
        vec2 n=center.rg*2.0-1.0;
        float z=dot(center.ba,vec2(256.0,1.0))*(255.0/65535.0);
        float ridge=0.0, edge=0.0;
        for(int i=0;i<4;i++){
            ivec2 delta=ivec2(i==0?1:(i==1?-1:0), i==2?1:(i==3?-1:0));
            ivec2 q=clamp(fp+delta,ivec2(0),ivec2(size.xy)-1);
            vec4 other=texelFetch(sampler2D(u_geometry,u_smp),q,0);
            // Splats clear the surface tag. Their contours continue to use the palette resolve.
            if(other.b+other.a==0.0) continue;
            float dz=(dot(other.ba,vec2(256.0,1.0))*(255.0/65535.0)-z)/depth_scale.x;
            edge=max(edge,smoothstep(.25,.65,dz));
            vec2 diff=other.rg*2.0-1.0-n;
            vec2 direction=vec2(float(delta.x),float(delta.y)*(opts.z>.5?-1.0:1.0));
            if(abs(dz)<.33) ridge=max(ridge,smoothstep(.20,.72,dot(diff,direction)));
        }
        c=mix(c,c*.45,edge*effect.x);
        c+=vec3(.15,.14,.11)*ridge*effect.y*(1.0-edge);
    }
    if(effect.z>0.0){
        vec2 half_at=(vec2(fp)+.5+mod(bloom_grid.xy,2.0))*.5;
        vec2 quarter_at=(half_at+floor(bloom_grid.xy*.5))*.5;
        vec3 h=textureLod(sampler2D(u_half,u_smp),half_at/vec2(textureSize(sampler2D(u_half,u_smp),0)),0.0).rgb;
        vec3 q=textureLod(sampler2D(u_quarter,u_smp),quarter_at/vec2(textureSize(sampler2D(u_quarter,u_smp),0)),0.0).rgb;
        c+=effect.z*(.35*h+.65*q);
    }
    if (grain.w > 0.0) {
        vec3 graded = c * vec3(1.03, 1.005, 0.975);
        c = mix(c, graded, effect.w);
    } else {
        c=mix(c,c*vec3(1.035,1.005,.975)+vec3(.006,.001,.003),effect.w);
    }
    if(finish.x>1.5 && !clear){
        float steps=finish.x-1.0;
        float threshold=(bayer((dp.x & 3) + ((dp.y & 3) << 2)) + .5) / 16.0;
        float ditherScale = finish.y * (1.0 - painted) * ditherShare.y;
        c=floor(clamp(c,0.0,1.0)*steps+.5+(threshold-.5)*ditherScale)/steps;
    }
#endif
#ifdef SOFT_LAYER
    frag_color = vec4(c, clear ? layer.a : 1.0);
#else
    frag_color = vec4(c, clear ? 0.0 : 1.0);
#endif
}
@end
@fs fs_resolve
@include_block body_resolve
@end
@fs fs_resolve_post
#define ART_POST 1
@include_block body_resolve
@end

@fs fs_resolve_layer
#define SOFT_LAYER 1
@include_block body_resolve
@end
@fs fs_resolve_layer_post
#define SOFT_LAYER 1
#define ART_POST 1
@include_block body_resolve
@end
@program resolve_layer vs_quad fs_resolve_layer
@program resolve_layer_post vs_quad fs_resolve_layer_post

// Raw diagnostic output in the same sampling grid as the CPU reference.
@fs fs_layer_raw
@image_sample_type u_raw_base unfilterable_float
layout(binding=0) uniform texture2D u_raw_base;
@image_sample_type u_raw_layer unfilterable_float
layout(binding=1) uniform texture2D u_raw_layer;
@sampler_type u_raw_smp nonfiltering
layout(binding=0) uniform sampler u_raw_smp;
layout(binding=1) uniform fs_layer_raw_params {
    vec4 raw_opts;
};
in vec2 v_uv;
out vec4 frag_color;
void main() {
    vec4 base = texture(sampler2D(u_raw_base,u_raw_smp),v_uv);
    vec4 layer = texture(sampler2D(u_raw_layer,u_raw_smp),v_uv);
    float baseAlpha = raw_opts.x > 0.5 ? 1.0 : base.a;
    float visibleBase = baseAlpha * (1.0 - layer.a);
    frag_color = vec4(layer.rgb + base.rgb * visibleBase, layer.a + visibleBase);
}
@end
@program layer_raw vs_quad fs_layer_raw

@program resolve vs_quad fs_resolve
@program resolve_post vs_quad fs_resolve_post

// The crop carries the visible contribution of just one own-palette model in
// depth.b. All other geometry participates in depth and colour blending.
@fs fs_detail
layout(binding=0) uniform texture2D detail_color;
layout(binding=1) uniform texture2D detail_depth;
layout(binding=2) uniform texture2D detail_palette;
@sampler_type detail_smp nonfiltering
layout(binding=0) uniform sampler detail_smp;
layout(binding=1) uniform fs_detail_params { vec4 palette; };
in vec2 v_uv;
out vec4 frag_color;
@include_block warm_palette
void main() {
    vec4 meta=texture(sampler2D(detail_depth, detail_smp), v_uv);
    float coverage=meta.b;
    if (coverage == 0.0) discard;
    vec3 source = texture(sampler2D(detail_color, detail_smp), v_uv).rgb;
    const int ranks[16] = int[16](0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5);
    ivec2 q = ivec2(v_uv * vec2(textureSize(sampler2D(detail_color, detail_smp), 0)));
    source += ((float(ranks[(q.x & 3) + 4*(q.y & 3)]) + 0.5)/16.0 - 0.5) * palette.z;
    vec3 color = vec3(0.0);
    float best = 1e9;
    for (int i=0; i<int(palette.y); i++) {
        vec3 entry = texelFetch(sampler2D(detail_palette, detail_smp), ivec2(i,int(palette.x)),0).rgb;
        vec3 delta = source-entry;
        float error = dot(delta*delta,vec3(0.30,0.55,0.15));
        if (error < best) { best=error; color=entry; }
    }
    vec3 background = texelFetch(sampler2D(detail_palette, detail_smp), ivec2(0, int(palette.x)), 0).rgb;
    if (coverage < 1.0 && all(equal(color, background))) discard;
    if(meta.g*255.0/coverage-palette.x*8.0>1.5) color=lit_palette(color,source);
    frag_color = vec4(color, 1.0);
}
@end

@program detail vs_quad fs_detail

@block pack_normal
vec4 pack_surface(vec3 view_position,float depth){
    vec3 normal=normalize(cross(dFdx(view_position),dFdy(view_position)));
    if(normal.z<0.0) normal=-normal;
    // Reserve depth code zero for surfaces without a geometric normal.
    float code=1.0+round(clamp(depth,0.0,1.0)*65534.0);
    return vec4(normal.xy*.5+.5, floor(code/256.0)/255.0,mod(code,256.0)/255.0);
}
@end

// Cut-outs of the look: a surface nearer the eye than a point kept in view, inside an ellipse
// around that point on the picture, is left out on a 4x4 ordered pattern anchored on the point.
@block look_cutout
layout(binding=2) uniform fs_cutout_params {
    vec4 cutout_at[8];  // xyz = a point kept in view (rotated into view space), w = world height of its floor
    vec4 cutout_shape;  // x = art pixels a world unit, y = the ellipse's half height (art pixels), z = its width over its height, w = how much nearer a surface must be
    vec4 cutout_dither; // x = share left out in the middle, y = squared radius from which it falls to none at the rim, z = object code never cut, w = number of points
    vec4 cutout_floor;  // x = nothing lower than this above a point's floor is cut
};
bool look_cut(vec3 at, float height, float code) {
    int count=int(cutout_dither.w+.5);
    if(count==0 || abs(code-cutout_dither.z)<.5) return false;
    const float order[16]=float[16](0.,8.,2.,10.,12.,4.,14.,6.,3.,11.,1.,9.,15.,7.,13.,5.);
    for(int i=0;i<8;i++){
        if(i>=count) break;
        vec4 o=cutout_at[i];
        if(at.z<=o.z+cutout_shape.w || height<=o.w+cutout_floor.x) continue;
        vec2 px=floor((at.xy-o.xy)*cutout_shape.x+.5);
        vec2 d=px/vec2(cutout_shape.y*cutout_shape.z,cutout_shape.y);
        float r=dot(d,d);
        if(r>=1.0) continue;
        vec2 q=mod(px,4.0);
        float threshold=(order[int(q.x+.5)+int(q.y+.5)*4]+.5)/16.0;
        if(threshold<cutout_dither.x*(1.0-smoothstep(cutout_dither.y,1.0,r))) return true;
    }
    return false;
}
@end
@block vertex_artmesh
layout(binding=0) uniform vs_artmesh_params {
    mat4 view;
    vec4 cam;
    vec4 dep;
    vec4 zr;
    vec4 object; // x = write instance object codes into the colour alpha
    vec4 backdrop;
};
in vec3 position;
in vec4 color;
in vec4 row0;
in vec4 row1;
in vec4 row2;
in vec4 top;
in vec4 lit;
in vec4 shade;
@include_block splat_material
@include_block splat_user_artmesh_vs
#ifdef ART_POST
out vec3 mesh_view_position;
flat out float mesh_material;
flat out float mesh_object;
out float mesh_height;
#endif
out vec3 mesh_color;
out vec3 mesh_uv;
flat out vec4 value_tint;
out vec3 facet_position;
flat out float facet_lit;
out float mesh_depth;
@include_block art_projection
void main() {
    vec4 local = vec4(position, 1);
    vec3 world = vec3(dot(row0,local),dot(row1,local),dot(row2,local));
    float tag = round(color.a * 255.0);
    // Tag 0 takes the instance's top swatch, 1 its lit swatch, any other its shade swatch.
    vec3 surfaceColor = color.rgb * (tag == 0.0 ? top.rgb : tag == 1.0 ? lit.rgb : shade.rgb);
    vec3 uv = vec3(color.rg, 0.0); // z = 1: the fragment stage samples the albedo at uv.xy
    float material = color.a > .99 ? SPLAT_MATERIAL_EMISSIVE : (tag >= 3.0 ? tag - 1.0 : SPLAT_MATERIAL_PLAIN);
    float facetLit = 0.0;          // 1: shaded by its facet normal where the lighting pass is off
    if (tag >= SPLAT_MESH_TAG_USER_FIRST && tag <= SPLAT_MESH_TAG_USER_LAST)
        splat_user_mesh_vertex(tag, surfaceColor, uv, material, facetLit);
    mesh_uv = uv;
    value_tint = vec4(lit.rgb, 1.0 - lit.a);
    facet_position = mat3(view) * world;
    facet_lit = facetLit;
    mesh_color = mix(surfaceColor, backdrop.rgb, backdrop.a);
#ifdef ART_POST
    mesh_view_position = mat3(view) * world;
    mesh_material = material;
    mesh_object = object.x > .5 ? top.a : 1.0;
    mesh_height = world.y;
#endif
    project_surface(world, mesh_depth);
}
@end
@vs vs_artmesh
@include_block vertex_artmesh
@end
@vs vs_artmesh_post
#define ART_POST 1
@include_block vertex_artmesh
@end

@block body_artmesh
#ifdef ART_POST
in vec3 mesh_view_position;
flat in float mesh_material;
flat in float mesh_object;
in float mesh_height;
#endif
in vec3 mesh_color;
in vec3 mesh_uv;
flat in vec4 value_tint;
in vec3 facet_position;
flat in float facet_lit;
in float mesh_depth;
#ifdef CASTER
layout(location=0) out vec4 frag_caster;
void main() { frag_caster = caster_value(mesh_depth, mesh_material); }
#else
layout(binding=0) uniform texture2D mesh_albedo;
layout(binding=0) uniform sampler mesh_sampler;
layout(location=0) out vec4 frag_color;
layout(location=1) out vec4 frag_depth;
#ifdef ART_POST
layout(location=2) out vec4 frag_geometry;
layout(location=3) out vec4 frag_surface;
@include_block look_cutout
#endif
@include_block splat_user_artmesh_fs
void main() {
#ifdef ART_POST
    if(look_cut(mesh_view_position,mesh_height,mesh_object*255.0)) discard;
    frag_geometry=pack_surface(mesh_view_position,mesh_depth);
    frag_surface=vec4(frag_geometry.rg*2.0-1.0,2.0*mesh_depth-1.0,mesh_material);
#endif
    vec3 baseCol = mesh_color;
    if (mesh_uv.z > .5) {
        vec4 tile = texture(sampler2D(mesh_albedo,mesh_sampler),mesh_uv.xy);
        // Optional alternate luminance in atlas alpha; the instance supplies its
        // reference colour and blend. Keep bright details from the authored RGB.
        vec3 alternate = value_tint.rgb * (tile.a * (255.0/128.0))
                       + .65 * max(tile.rgb - value_tint.rgb, vec3(0.0));
        vec3 albedo = mix(tile.rgb, alternate, value_tint.a);
        baseCol = splat_user_mesh_texel(tile, albedo, mesh_color * albedo);
    }
#ifdef ART_POST
    frag_color = vec4(baseCol, mesh_object > .99 ? 1.0 : (128.0 + round(mesh_object*255.0))/255.0);
#else
    frag_color = vec4(baseCol,1);
#endif
#ifndef ART_POST
    if(facet_lit>.5){
        vec3 normal=normalize(cross(dFdx(facet_position),dFdy(facet_position)));
        normal=normal.z<0.0 ? -normal : normal;
        float diffuse=max(0.0,dot(normal,normalize(vec3(-.55,.77,.39))));
        frag_color.rgb*=.62+.54*diffuse;
    }
#endif
    frag_depth = vec4(mesh_depth,0,0,1);
}
#endif
@end
@fs fs_artmesh

@include_block body_artmesh
@end
@fs fs_artmesh_cast
#define ART_POST 1
#define CASTER 1
@include_block caster_value
@include_block body_artmesh
@end
@fs fs_artmesh_post
#define ART_POST 1

@include_block pack_normal
@include_block body_artmesh
@end
@program artmesh vs_artmesh fs_artmesh
@program artmesh_post vs_artmesh_post fs_artmesh_post
@program artmesh_cast vs_artmesh_post fs_artmesh_cast

@block vertex_artsurface
@include_block splat_material
@include_block splat_user_artsurface_vs
layout(binding=0) uniform vs_artsurface_params { mat4 view; vec4 cam; vec4 dep; vec4 zr; vec4 model_pose; vec4 model_offset; };
in vec3 position;
in vec4 dark;
in vec4 base;
in vec4 light;
in vec4 accent;
in vec4 material;
#ifdef ART_POST
out vec3 surface_view_position;
flat out float surface_material;
flat out float surface_tag;
flat out vec3 surface_up;
#endif
out vec3 world;
out vec3 c0;
out vec3 c1;
out vec3 c2;
out vec3 c3;
out vec3 info;
out float surface_depth;
@include_block art_projection
void main() {
    world=position;
    c0=dark.rgb; c1=base.rgb; c2=light.rgb; c3=accent.rgb;
    info=material.rgb*255.0;
    vec2 p=model_pose.xy+vec2(position.x*model_pose.z-position.z*model_pose.w,position.x*model_pose.w+position.z*model_pose.z);
    vec3 placed=vec3(p.x,position.y+model_offset.x,p.y);
#ifdef ART_POST
    surface_view_position=mat3(view)*placed;
    if(info.x==float(SPLAT_SURFACE_KIND_SMOOTH)){
        vec3 n=(dark.rgb*255.0-128.0)/127.0;
        c0=mat3(view)*vec3(n.x*model_pose.z-n.z*model_pose.w,n.y,n.x*model_pose.w+n.z*model_pose.z);
    }
    surface_material=splat_user_surface_material(info.x,material.a>.99 ? SPLAT_MATERIAL_EMISSIVE : (material.a*255.0>=3.0 ? round(material.a*255.0)-1.0 : SPLAT_MATERIAL_PLAIN));
    surface_tag=material.a*255.0;
    surface_up=mat3(view)*vec3(0,1,0);
#endif
    project_surface(placed,surface_depth);
}
@end
@vs vs_artsurface
@include_block vertex_artsurface
@end
@vs vs_artsurface_post
#define ART_POST 1
@include_block vertex_artsurface
@end

@block body_artsurface
@include_block splat_material
#ifdef ART_POST
in vec3 surface_view_position;
flat in float surface_material;
flat in float surface_tag;
flat in vec3 surface_up;
#endif
layout(binding=0) uniform texture2D surface_atlas;
layout(binding=0) uniform sampler surface_sampler;
in vec3 world;
in vec3 c0;
in vec3 c1;
in vec3 c2;
in vec3 c3;
in vec3 info;
in float surface_depth;
#ifdef CASTER
layout(location=0) out vec4 frag_caster;
void main() {
    // A cutout face casts the shape of its ink.
    if(int(info.x+0.5)==SPLAT_SURFACE_KIND_CUTOUT){
        vec2 tile_uv=c0.rg*(151.0/160.0)+4.5/160.0;
        float tile=floor(c0.b*255.0+.5);
        vec2 uv=(vec2(mod(tile,8.0),floor(tile/8.0))+tile_uv)/8.0;
        if(textureGrad(sampler2D(surface_atlas,surface_sampler),uv,dFdx(tile_uv)/8.0,dFdy(tile_uv)/8.0).a<.45) discard;
    }
    frag_caster = caster_value(surface_depth, surface_material);
}
#else
layout(binding=1) uniform fs_artsurface_params { vec4 surface_backdrop; vec4 object; };
// object.x = write the object codes the consumer hook returns into the colour alpha
layout(location=0) out vec4 frag_color;
layout(location=1) out vec4 frag_depth;
#ifdef ART_POST
layout(location=2) out vec4 frag_geometry;
layout(location=3) out vec4 frag_surface;
@include_block look_cutout
#endif
@include_block splat_user_artsurface_fs
void main() {
#ifdef ART_POST
    if(look_cut(surface_view_position,world.y,-1000.0)) discard;
    frag_geometry=pack_surface(surface_view_position,surface_depth);
    if(info.x==float(SPLAT_SURFACE_KIND_SMOOTH)){
        vec3 n=c0*inversesqrt(max(dot(c0,c0),1e-8));
        frag_geometry.xy=(n.z<0.0?-n.xy:n.xy)*.5+.5;
    }
    frag_surface=vec4(frag_geometry.rg*2.0-1.0,2.0*surface_depth-1.0,surface_material);
#endif
    int kind=int(info.x+0.5);
    vec3 col=c1;
    // Packed UV and tile id reuse three unneeded colour channels on cutout faces.
    vec2 tile_uv=c0.rg*(151.0/160.0)+4.5/160.0;
    vec2 du=dFdx(tile_uv)/8.0, dv=dFdy(tile_uv)/8.0;
    if(kind==SPLAT_SURFACE_KIND_CUTOUT){
        float tile=floor(c0.b*255.0+.5);
        vec2 uv=(vec2(mod(tile,8.0),floor(tile/8.0))+tile_uv)/8.0;
        vec4 ink=textureGrad(sampler2D(surface_atlas,surface_sampler),uv,du,dv);
        if(ink.a<.45) discard;
        col=ink.rgb*c1;
    }
    col=splat_user_surface_colour(kind,col);
    float object_alpha=1.;
#ifdef ART_POST
    if(object.x>.5){
        vec3 face_normal=normalize(cross(dFdx(surface_view_position),dFdy(surface_view_position)));
        if(face_normal.z<0.) face_normal=-face_normal;
        float object_code=splat_user_surface_object(float(kind),surface_tag,face_normal,surface_up);
        if(object_code>=0.) object_alpha=(128.+round(object_code))/255.;
    }
#endif
    frag_color=vec4(mix(col,surface_backdrop.rgb,surface_backdrop.a),object_alpha);
    frag_depth=vec4(surface_depth,0,0,1);
}
#endif
@end
@fs fs_artsurface

@include_block body_artsurface
@end
@fs fs_artsurface_cast
#define ART_POST 1
#define CASTER 1
@include_block caster_value
@include_block body_artsurface
@end
@fs fs_artsurface_post
#define ART_POST 1

@include_block pack_normal
@include_block body_artsurface
@end
@program artsurface vs_artsurface fs_artsurface
@program artsurface_post vs_artsurface_post fs_artsurface_post
@program artsurface_cast vs_artsurface_post fs_artsurface_cast

@fs fs_bloom
layout(binding=1) uniform fs_bloom_params {
    vec4 blur; // threshold, knee, source inverse width and height
    vec4 grid; // x, y = offset of the world-anchored 2x2 blocks in source pixels; z, w = target size
};
layout(binding=0) uniform texture2D u_bright;
layout(binding=0) uniform sampler bloom_smp;
in vec2 v_uv;
out vec4 frag_color;
void main(){
    vec3 sum=vec3(0);
    for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++){
        // Each target texel gathers the same world pixels wherever the camera stands.
        vec2 centre=(2.0*v_uv*grid.zw-grid.xy)*blur.zw;
        vec3 sample_color=textureLod(sampler2D(u_bright,bloom_smp),centre+vec2(float(x),float(y))*blur.zw*1.5,0.0).rgb;
        float lum=dot(sample_color,vec3(.30,.55,.15));
        float weight=float((2-abs(x))*(2-abs(y)))/16.0;
        sum+=weight*sample_color*(blur.y>0.0?smoothstep(blur.x,blur.x+blur.y,lum):1.0);
    }
    frag_color=vec4(sum,1);
}
@end
@program bloom vs_quad fs_bloom

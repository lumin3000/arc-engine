#include "bedrock/engine_host.h"
#include "artsurface.h"
#include "../../../external/sokol/c/sokol_gfx.h"
#include "splat_shader.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

struct ArtSurface {
    sg_buffer geometry;
    int count;
    float center[3], half[3];
    Splat_Vec4 pose;
    float elevation;
    bool shown, posed;
    struct ArtSurface *next, *previous;
};
static ArtSurface *surfaces;
static size_t bytes;
static bool object_codes;
void artsurface_object_codes(bool enabled) { object_codes = enabled; splat_picture_changed(); }
static sg_pipeline pipeline, cast_pipeline;
static sg_shader shader;
static fs_cutout_params_t cutouts;
void artsurface_cutouts(const void *params, size_t size) {
    if (size != sizeof cutouts) { LOG_ERROR("[artsurface] cut-out parameters of %zu bytes, %zu expected\n", size, sizeof cutouts); exit(1); }
    memcpy(&cutouts, params, size);
}
static void check(bool ok, const char *operation) {
    if(!ok) { LOG_ERROR("[artsurface] %s failed\n",operation); exit(1); }
}
// One immutable 8 x 8 sheet for cutout faces. Average nearby texels at distant zooms.
static sg_image atlas;
static sg_view atlas_view;
static sg_sampler atlas_sampler;
void artsurface_atlas(const uint8_t *rgba, int size) {
    check(!atlas.id && rgba && size > 0, "atlas input");
    splat_picture_changed();
    sg_image_desc desc={.width=size,.height=size,.pixel_format=SG_PIXELFORMAT_RGBA8,.label="surface-atlas"};
    desc.data.mip_levels[0]=(sg_range){rgba,(size_t)size*size*4};
    desc.num_mipmaps=1;
    const uint8_t *last=rgba;
    for (int n=size; n>=64 && n%2==0 && desc.num_mipmaps<5; n/=2) {
        uint8_t *next=malloc((size_t)n*n);
        check(next!=NULL,"atlas mip allocation");
        for(int y=0;y<n;y+=2) for(int x=0;x<n;x+=2) for(int c=0;c<4;c++){
            const uint8_t *q=last+4*(y*n+x)+c;
            next[(y/2*n/2+x/2)*4+c]=(uint8_t)((q[0]+q[4]+q[n*4]+q[n*4+4]+2)/4);
        }
        desc.data.mip_levels[desc.num_mipmaps++]=(sg_range){next,(size_t)n*n};
        last=next;
    }
    atlas=sg_make_image(&desc);
    for(int i=1;i<desc.num_mipmaps;i++) free((void *)desc.data.mip_levels[i].ptr);
    atlas_view=sg_make_view(&(sg_view_desc){.texture.image=atlas});
    atlas_sampler=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_LINEAR,.mag_filter=SG_FILTER_LINEAR,
        .mipmap_filter=SG_FILTER_LINEAR,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    check(sg_query_image_state(atlas)==SG_RESOURCESTATE_VALID,"atlas upload");
}
static void setup(void) {
    if (!atlas.id) { const uint8_t white[]={255,255,255,255}; artsurface_atlas(white,1); }
    shader=sg_make_shader(splat_post_enabled() ? artsurface_post_shader_desc(engine_shader_backend()) : artsurface_shader_desc(engine_shader_backend()));
    sg_pipeline_desc desc={
        .shader=shader,
        .layout={.buffers={{.stride=sizeof(ArtSurfaceVertex)}},.attrs={
            [ATTR_artsurface_position]={.format=SG_VERTEXFORMAT_FLOAT3},
            [ATTR_artsurface_dark]={.format=SG_VERTEXFORMAT_UBYTE4N},
            [ATTR_artsurface_base]={.format=SG_VERTEXFORMAT_UBYTE4N},
            [ATTR_artsurface_light]={.format=SG_VERTEXFORMAT_UBYTE4N},
            [ATTR_artsurface_accent]={.format=SG_VERTEXFORMAT_UBYTE4N},
            [ATTR_artsurface_material]={.format=SG_VERTEXFORMAT_UBYTE4N}}},
        .depth={.pixel_format=SG_PIXELFORMAT_DEPTH,.compare=SG_COMPAREFUNC_LESS_EQUAL,.write_enabled=true},
        .color_count = splat_post_enabled() ? 4 : 2,.colors={{.pixel_format=SG_PIXELFORMAT_RGBA8},{.pixel_format=SG_PIXELFORMAT_RGBA8},{.pixel_format=SG_PIXELFORMAT_RGBA8},{.pixel_format=SG_PIXELFORMAT_RGBA16F}},
        .sample_count=1,.label="artsurface-pipeline"};
    pipeline=sg_make_pipeline(&desc);
    check(sg_query_pipeline_state(pipeline)==SG_RESOURCESTATE_VALID,"pipeline creation");
    if(!splat_post_enabled()) return;
    desc.shader=sg_make_shader(artsurface_cast_shader_desc(engine_shader_backend()));
    desc.color_count=1;
    desc.colors[0].pixel_format=SG_PIXELFORMAT_R16F;
    desc.label="artsurface-cast-pipeline";
    cast_pipeline=sg_make_pipeline(&desc);
    check(sg_query_pipeline_state(cast_pipeline)==SG_RESOURCESTATE_VALID,"cast pipeline creation");
}
ArtSurface *artsurface_create(const ArtSurfaceVertex *v, int n) {
    if(!n) return NULL;
    if(!pipeline.id) setup();
    ArtSurface *s=calloc(1,sizeof *s);
    check(s!=NULL,"surface allocation");
    const size_t size=(size_t)n*sizeof *v;
    s->geometry=sg_make_buffer(&(sg_buffer_desc){.data={v,size},.label="art-world-chunk"});
    check(sg_query_buffer_state(s->geometry)==SG_RESOURCESTATE_VALID,"geometry upload");
    bytes+=size;
    s->count=n;
    s->pose.v[2]=1;
    s->shown=true;
    for(int k=0;k<3;k++){
        float lo=v[0].position[k], hi=lo;
        for(int i=1;i<n;i++) { lo=fminf(lo,v[i].position[k]); hi=fmaxf(hi,v[i].position[k]); }
        s->center[k]=(lo+hi)*.5f; s->half[k]=(hi-lo)*.5f;
    }
    s->next=surfaces;
    if(surfaces) surfaces->previous=s;
    surfaces=s;
    splat_static_changed();
    return s;
}
void artsurface_pose(ArtSurface *s, float x, float z, float heading, bool shown) {
    artsurface_pose3(s,x,0,z,heading,shown);
}
void artsurface_pose3(ArtSurface *s, float x, float y, float z, float heading, bool shown) {
    if(!s) return;
    if (!s->posed) {
        s->posed = true;
        splat_static_changed();
    }
    const Splat_Vec4 pose={{x,z,cosf(heading),sinf(heading)}};
    if (memcmp(&s->pose,&pose,sizeof pose) || s->elevation!=y || s->shown!=shown) splat_picture_changed();
    s->pose=pose;
    s->elevation=y;
    s->shown=shown;
}
void artsurface_destroy(ArtSurface *s) {
    if(!s) return;
    if (s->posed) splat_picture_changed(); else splat_static_changed();
    if(s->previous) s->previous->next=s->next; else surfaces=s->next;
    if(s->next) s->next->previous=s->previous;
    sg_destroy_buffer(s->geometry);
    bytes-=(size_t)s->count*sizeof(ArtSurfaceVertex);
    free(s);
}
bool artsurface_visible(void) { return surfaces!=NULL; }
size_t artsurface_bytes(void) { return bytes; }
static bool in_view(const ArtSurface *s, const Splat_Mat4 *v, Splat_Vec4 cam, float focal) {
    for(int axis=0;axis<2;axis++){
        const float *p=s->pose.v;
        float center=cam.v[axis]+focal*(v->v[axis]*p[0]+v->v[8+axis]*p[1]+v->v[4+axis]*s->elevation), radius=1;
        const float coeff[]={v->v[axis]*p[2]+v->v[8+axis]*p[3],v->v[4+axis],
                             -v->v[axis]*p[3]+v->v[8+axis]*p[2]};
        for(int k=0;k<3;k++){
            float a=coeff[k]*focal;
            center+=s->center[k]*a;
            radius+=s->half[k]*fabsf(a);
        }
        if(center+radius<0 || center-radius>cam.v[axis+2]) return false;
    }
    return true;
}
static void draw(const Splat_Mat4 *v, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr, const fs_artsurface_params_t *colors, bool dynamic, Splat_Vec4 bounds) {
    if(!surfaces) return;
    vs_artsurface_params_t params={.view=*v,.cam=cam,.dep=dep,.zr=zr};
    sg_apply_pipeline(colors ? pipeline : cast_pipeline);
    params.model_pose.v[2]=1;
    sg_apply_uniforms(UB_vs_artsurface_params,&SG_RANGE(params));
    if(colors) sg_apply_uniforms(UB_fs_artsurface_params,&(sg_range){colors,sizeof *colors});
    if(colors && splat_post_enabled()) sg_apply_uniforms(UB_fs_cutout_params,&SG_RANGE(cutouts));
    for(ArtSurface *s=surfaces;s;s=s->next) {
        if ((!colors && s->posed != dynamic) || !s->shown || !in_view(s,v,bounds,dep.v[2])) continue;
        if(memcmp(&params.model_pose,&s->pose,sizeof s->pose) || params.model_offset.v[0]!=s->elevation){
            params.model_offset.v[0]=s->elevation;
            params.model_pose=s->pose;
            sg_apply_uniforms(UB_vs_artsurface_params,&SG_RANGE(params));
        }
        sg_apply_bindings(&(sg_bindings){.vertex_buffers={s->geometry}, .views[VIEW_surface_atlas]=atlas_view, .samplers[SMP_surface_sampler]=atlas_sampler});
        sg_draw(0,s->count,1);
    }
}
void artsurface_draw(const Splat_Mat4 *v, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr, Splat_Vec4 tint) {
    const fs_artsurface_params_t colors={.surface_backdrop=tint,.object={{object_codes?1.0f:0.0f,0,0,0}}};
    draw(v,cam,dep,zr,&colors,false,cam);
}
void artsurface_cast(const Splat_Mat4 *v, Splat_Vec4 cam, Splat_Vec4 dep, Splat_Vec4 zr, bool dynamic, Splat_Vec4 bounds) {
    draw(v,cam,dep,zr,NULL,dynamic,bounds);
}


// Stands in for sprite_batch.c in a build without the sprite2d module: no atlas,
// no quad arrays, nothing drawn. The quad pipeline still samples an atlas slot,
// so it gets one white texel.

#include "render.h"
#include "../../../external/sokol/c/sokol_gfx.h"
#include <stdint.h>

sg_image sprite_batch_init(void) {
  static const uint8_t white[4] = {255, 255, 255, 255};
  return sg_make_image(&(sg_image_desc){
      .width = 1,
      .height = 1,
      .pixel_format = SG_PIXELFORMAT_RGBA8,
      .data.mip_levels[0] = {.ptr = white, .size = sizeof(white)},
      .label = "no-atlas",
  });
}

void sprite_batch_frame_begin(void) {}
void sprite_batch_upload(void) {}
void sprite_batch_draw(const void *default_vs_mvp) { (void)default_vs_mvp; }
void sprite_batch_draw_overlay(void) {}

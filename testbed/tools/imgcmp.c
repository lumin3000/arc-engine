// imgcmp - compares a screenshot with its expected image, pixel by pixel.
//
// usage: imgcmp <actual.png> <expected.png> <channel_tolerance> <max_differing_pixels>
//   A pixel differs when any of its R, G, B channels is off by more than channel_tolerance.
// exit code: 0 = at most max_differing_pixels differ; 1 = more differ, or the sizes differ;
//            2 = usage or file error.

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <stdio.h>
#include <stdlib.h>

static int parse_count(const char *text, long *out) {
  char *end;
  *out = strtol(text, &end, 10);
  return *text && !*end && *out >= 0;
}

int main(int argc, char **argv) {
  long tolerance, max_differing;
  if (argc != 5 || !parse_count(argv[3], &tolerance) || !parse_count(argv[4], &max_differing)) {
    fprintf(stderr, "usage: imgcmp <actual.png> <expected.png> <channel_tolerance> <max_differing_pixels>\n");
    return 2;
  }
  int aw, ah, ew, eh, channels;
  unsigned char *actual = stbi_load(argv[1], &aw, &ah, &channels, 3);
  if (!actual) {
    fprintf(stderr, "imgcmp: cannot load %s\n", argv[1]);
    return 2;
  }
  unsigned char *expected = stbi_load(argv[2], &ew, &eh, &channels, 3);
  if (!expected) {
    fprintf(stderr, "imgcmp: cannot load %s\n", argv[2]);
    return 2;
  }
  if (aw != ew || ah != eh) {
    fprintf(stderr, "imgcmp: FAIL size %dx%d, expected %dx%d (%s)\n", aw, ah, ew, eh, argv[1]);
    return 1;
  }
  long pixels = (long)aw * ah, differing = 0;
  int max_diff = 0;
  for (long i = 0; i < pixels; i++) {
    int worst = 0;
    for (int c = 0; c < 3; c++) {
      int d = abs((int)actual[i * 3 + c] - (int)expected[i * 3 + c]);
      if (d > worst) worst = d;
    }
    if (worst > max_diff) max_diff = worst;
    if (worst > tolerance) differing++;
  }
  int ok = differing <= max_differing;
  fprintf(ok ? stdout : stderr,
          "imgcmp: %s differing_pixels=%ld of %ld (limit %ld, channel tolerance %ld) max_channel_diff=%d (%s)\n",
          ok ? "OK" : "FAIL", differing, pixels, max_differing, tolerance, max_diff, argv[1]);
  return ok ? 0 : 1;
}

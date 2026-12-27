// The rasteriser's row copies, eight or four pixels at a time: 32-bit surface <-> the 16-bit rows it
// composites in. AIR's own (air_orig_*) take one pixel at a time on this build; same results.
// tests/native/blend.spec.ts compares them. native/retarget/ir-patches.txt renames AIR's.
#include "../../air_names.h"
#include "../fields.h"
#include "pixels.h"

// CRaster
#define RASTER_SURFACE 60  // uint32_t*, where the row begins
#define RASTER_HAS_ALPHA 225  // bool
#define RASTER_BITS 228  // the whole surface
#define RASTER_HEIGHT 236
#define RASTER_ALPHA_KIND 240
#define RASTER_STRIDE 244
#define RASTER_LEFT 248

static inline uint32_t *surface_at(const char *raster, int x) {
  return FIELD(raster, RASTER_SURFACE, uint32_t *) + FIELD(raster, RASTER_LEFT, int) + x;
}

void CRaster_DrawRGBSlab32(char *raster, int left, int right, const RGBI *source, int is_opaque) {
  if (!raster || !FIELD(raster, RASTER_SURFACE, uint32_t *)) {
    return;
  }
  uint32_t *output = surface_at(raster, left);
  const v128_t low_bytes = wasm_i16x8_const_splat(255);
  const v128_t opaque = is_opaque ? wasm_i32x4_const_splat(0xff000000) : wasm_i32x4_const_splat(0);
  int count = right - left;
  for (; count >= 4; count -= 4, output += 4, source += 4) {
    v128_t first = wasm_v128_and(wasm_v128_load(source), low_bytes);
    v128_t second = wasm_v128_and(wasm_v128_load(source + 2), low_bytes);
    wasm_v128_store(output, wasm_v128_or(opaque, wasm_u8x16_narrow_i16x8(first, second)));
  }
  for (; count > 0; count--, output++, source++) {
    v128_t pixel = wasm_v128_and(wasm_v128_load64_zero(source), low_bytes);
    wasm_v128_store32_lane(output, wasm_v128_or(opaque, wasm_u8x16_narrow_i16x8(pixel, pixel)), 0);
  }
}

// `added`: bits that every pixel gets
static inline void widen(const uint32_t *source, RGBI *output, int count, v128_t added) {
  for (; count >= 4; count -= 4, source += 4, output += 4) {
    v128_t pixels = wasm_v128_load(source);
    wasm_v128_store(output, wasm_v128_or(added, wasm_u16x8_extend_low_u8x16(pixels)));
    wasm_v128_store(output + 2, wasm_v128_or(added, wasm_u16x8_extend_high_u8x16(pixels)));
  }
  for (; count > 0; count--, source++, output++) {
    v128_t pixel = wasm_u16x8_extend_low_u8x16(wasm_v128_load32_zero(source));
    wasm_v128_store64_lane(output, wasm_v128_or(added, pixel), 0);
  }
}

void CRaster_GetBackground32(char *raster, int left, int right, RGBI *output) {
  const uint32_t *source = surface_at(raster, left);
  const uint32_t *end = (const uint32_t *)(FIELD(raster, RASTER_BITS, char *) +
                                           FIELD(raster, RASTER_HEIGHT, int) *
                                               FIELD(raster, RASTER_STRIDE, int));
  if (source >= end) {
    return;
  }
  int count = right - left, in_surface = end - source;
  if (count < 0 || count > in_surface) {
    count = in_surface;
  }
  _Bool becomes_opaque = FIELD(raster, RASTER_HAS_ALPHA, uint8_t) &&
                         FIELD(raster, RASTER_ALPHA_KIND, int) != 2;
  widen(source, output, count,
        becomes_opaque ? wasm_i16x8_const(0, 0, 0, 255, 0, 0, 0, 255) : wasm_i16x8_const_splat(0));
}

// ---- A row of a 32-bit bitmap: here only where it is copied pixel for pixel, the rest (scaled, rotated)
// stays AIR's

typedef struct {  // the beginning of BltInfo
  int field_0;
  void *bitmap;  // SBitmapCore
  int step_x, step_y;  // 16.16
} BlitInfo;

#define BITMAP_STRIDE 56

typedef struct {
  int x, y;  // 16.16
} SPoint;

char *SBitmapCore_GetBMBaseAddr(void *bitmap);
void air_orig_Blt32toI(BlitInfo *info, SPoint *at, int count, RGBI *output);

void CRaster_Blt32toI(BlitInfo *info, SPoint *at, int count, RGBI *output) {
  if (count < 1) {
    return;
  }
  int x = at->x >> 16, end = at->x + info->step_x * count;
  if (info->step_y || end >> 16 != x + count) {
    air_orig_Blt32toI(info, at, count, output);
    return;
  }
  const char *row = SBitmapCore_GetBMBaseAddr(info->bitmap) +
                    (at->y >> 16) * FIELD(info->bitmap, BITMAP_STRIDE, int);
  at->x = end;
  widen((const uint32_t *)row + x, output, count, wasm_i16x8_const_splat(0));
}

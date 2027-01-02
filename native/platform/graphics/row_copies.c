// The rasteriser's row copies, eight or four pixels at a time: 32-bit surface <-> the 16-bit rows it
// composites in. AIR's own (air_orig_*) take one pixel at a time on this build; same results, but for the
// rows of a part of the stage (CRaster_GetBackground32). tests/native/blend.spec.ts compares them.
// native/retarget/ir-patches.txt renames AIR's.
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

// A part of the stage that is redrawn has a surface of its own, only as wide as the part, and addressed with
// the stage's x and y. AIR stops reading at the pixel address where a surface of the stage's height would
// end, which such rows pass near the bottom: the edges drawn there were blended with whatever was in memory.
// The row's beginning says whether it is one of the surface's
void CRaster_GetBackground32(char *raster, int left, int right, RGBI *output) {
  const char *end = FIELD(raster, RASTER_BITS, char *) +
                    FIELD(raster, RASTER_HEIGHT, int) * FIELD(raster, RASTER_STRIDE, int);
  if (FIELD(raster, RASTER_SURFACE, char *) >= end) {
    return;
  }
  const uint32_t *source = surface_at(raster, left);
  int count = right - left;
  _Bool becomes_opaque = FIELD(raster, RASTER_HAS_ALPHA, uint8_t) &&
                         FIELD(raster, RASTER_ALPHA_KIND, int) != 2;
  widen(source, output, count,
        becomes_opaque ? wasm_i16x8_const(0, 0, 0, 255, 0, 0, 0, 255) : wasm_i16x8_const_splat(0));
}

// ---- A 32-bit bitmap drawn pixel for pixel over the row (CompositeFastBitmapSlab): each premultiplied pixel
// over two pixels' worth of 16-bit channels. AIR's loop, four at a time; ir-patches.txt calls this before it
// and leaves it unreached.

// Two pixels of the row. `pixels` is theirs, widened; `alpha` is theirs, one per 32-bit lane of the row
static inline v128_t over_two(v128_t below, v128_t pixels, v128_t alpha) {
  v128_t rest = wasm_i32x4_sub(wasm_i32x4_splat(256), alpha);
  v128_t over = wasm_u32x4_shr(wasm_i32x4_mul(below, rest), 8);
  over = wasm_v128_and(wasm_i32x4_add(over, pixels), wasm_i32x4_splat(0x00ff00ff));
  // an opaque pixel replaces what is there, an empty one leaves it
  over = wasm_v128_bitselect(pixels, over, wasm_i32x4_eq(alpha, wasm_i32x4_splat(255)));
  return wasm_v128_bitselect(below, over, wasm_i32x4_eq(alpha, wasm_i32x4_splat(0)));
}

static inline void composite_one(const uint32_t *source, RGBI *output) {
  v128_t pixel = wasm_v128_load32_zero(source);
  v128_t alpha = wasm_i32x4_splat((int)(*source >> 24));
  v128_t result = over_two(wasm_v128_load64_zero(output), wasm_u16x8_extend_low_u8x16(pixel), alpha);
  wasm_v128_store64_lane(output, result, 0);
}

void reflashed_fast_bitmap_row(const uint32_t *source, RGBI *output, int count) {
  for (; count >= 4; count -= 4, source += 4, output += 4) {
    v128_t pixels = wasm_v128_load(source);
    v128_t alpha = wasm_u32x4_shr(pixels, 24);
    if (!wasm_v128_any_true(alpha)) {
      continue;
    }
    v128_t first = wasm_u16x8_extend_low_u8x16(pixels), second = wasm_u16x8_extend_high_u8x16(pixels);
    if (!wasm_i32x4_all_true(wasm_i32x4_eq(alpha, wasm_i32x4_splat(255)))) {
      first = over_two(wasm_v128_load(output), first, wasm_i32x4_shuffle(alpha, alpha, 0, 0, 1, 1));
      second = over_two(wasm_v128_load(output + 2), second, wasm_i32x4_shuffle(alpha, alpha, 2, 2, 3, 3));
    }
    wasm_v128_store(output, first);
    wasm_v128_store(output + 2, second);
  }
  for (; count > 0; count--, source++, output++) {
    composite_one(source, output);
  }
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

// ---- A row of an 8-bit bitmap: each byte is an entry of the bitmap's colour table. AIR's own, grafted from
// its arm64 build, takes a pixel at a time and asks the bitmap for the table and checks it at each one.

char *SBitmapCore_GetBMColorTable(void *bitmap);
void air_orig_Blt8toI(BlitInfo *info, SPoint *at, int count, RGBI *output);

#define COLORS 4  // where the entries are in SColorTable, after their number

static inline void put_four(const uint32_t *colors, const uint8_t *row, int x0, int x1, int x2, int x3,
                            RGBI *output) {
  v128_t pixels = wasm_v128_load32_zero(&colors[row[x0]]);
  pixels = wasm_v128_load32_lane(&colors[row[x1]], pixels, 1);
  pixels = wasm_v128_load32_lane(&colors[row[x2]], pixels, 2);
  pixels = wasm_v128_load32_lane(&colors[row[x3]], pixels, 3);
  wasm_v128_store(output, wasm_u16x8_extend_low_u8x16(pixels));
  wasm_v128_store(output + 2, wasm_u16x8_extend_high_u8x16(pixels));
}

static inline void put_one(uint32_t color, RGBI *output) {
  v128_t pixel = wasm_u16x8_extend_low_u8x16(wasm_u32x4_splat(color));
  wasm_v128_store64_lane(output, pixel, 0);
}

void CRaster_Blt8toI(BlitInfo *info, SPoint *at, int count, RGBI *output) {
  if (count < 1) {
    return;
  }
  const uint8_t *base = (const uint8_t *)SBitmapCore_GetBMBaseAddr(info->bitmap);
  const char *table = SBitmapCore_GetBMColorTable(info->bitmap);
  if (!table) {
    air_orig_Blt8toI(info, at, count, output);
    return;
  }
  const uint32_t *colors = (const uint32_t *)(table + COLORS);
  int stride = FIELD(info->bitmap, BITMAP_STRIDE, int);
  int x = at->x, step = info->step_x;

  if (!info->step_y) {
    const uint8_t *row = base + (at->y >> 16) * stride;
    int end = (int)((unsigned)x + (unsigned)step * count);
    at->x = end;
    if (end >> 16 == count + (x >> 16)) {
      // pixel for pixel
      for (row += x >> 16; count >= 4; count -= 4, row += 4, output += 4) {
        put_four(colors, row, 0, 1, 2, 3, output);
      }
      for (; count > 0; count--, row++, output++) {
        put_one(colors[*row], output);
      }
      return;
    }
    // Magnified, neighbours mostly have the same source pixel
    for (; count >= 4; count -= 4, output += 4, x += 4 * step) {
      if (((int64_t)x + 3 * (int64_t)step) >> 16 == x >> 16) {
        v128_t pixels = wasm_u16x8_extend_low_u8x16(wasm_u32x4_splat(colors[row[x >> 16]]));
        wasm_v128_store(output, pixels);
        wasm_v128_store(output + 2, pixels);
      } else {
        put_four(colors, row, x >> 16, (x + step) >> 16, (x + 2 * step) >> 16, (x + 3 * step) >> 16, output);
      }
    }
    for (; count > 0; count--, output++, x += step) {
      put_one(colors[row[x >> 16]], output);
    }
    return;
  }

  // Turned: the row changes too
  int y = at->y;
  for (; count > 0; count--, output++, x += step, y += info->step_y) {
    put_one(colors[base[(y >> 16) * stride + (x >> 16)]], output);
  }
  at->x = x;
  at->y = y;
}

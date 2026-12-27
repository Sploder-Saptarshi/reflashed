// CRaster::Blt32to32BA and Blt32toIBA: a row of a smoothed 32 bit bitmap, sampled like the Windows Flash
// Player's SIMD code, which has four ways of doing it (read from its code, checked with
// tests/movies/adobe/src/bitmaps). native/retarget/ir-patches.txt renames AIR's.
#include <stdint.h>
#include <wasm_simd128.h>
#include "../../air_names.h"
#include "../fields.h"

typedef enum {
  // The row is level and all of it between two columns: down first, then sideways, 8 bit fractions, each step
  // rounded
  // down
  LEVEL,
  // The other way round, for Blt32to32BA
  SLANTED,
  // One weight a corner from 7 bit fractions, all of the row: slanted in Blt32toIBA, short rows in both
  WEIGHTS,
  // One weight a corner from 8 bit fractions, as AIR for iOS does all of it: what LEVEL's and SLANTED's
  // groups of four
  // leave over, and bitmaps one pixel wide or high
  CORNERS,
} Sampling;

// SBitmapCore
#define BITMAP_WIDTH 40
#define BITMAP_HEIGHT 48
#define BITMAP_STRIDE 56

// RColor
#define COLOR_IS_TRANSPARENT 44
#define COLOR_STYLE 80  // its byte 2 has flags

enum { AVERAGES_WHILE_SHRINKING = 4 };

typedef struct {  // 16.16
  int32_t x, y;
} SPoint;

typedef struct {
  char *color;
  void *bitmap;
  int32_t step_x, step_y;
  int32_t field_16;
  int32_t scale_x, scale_y;
} BlitInfo;

void *SBitmapCore_GetBMBaseAddr(void *bitmap);
void air_orig_Blt32toIBA(const BlitInfo *info, SPoint *at, int count, uint64_t *output);

// ---- Mixing four corners. The vectors are [left, right] of a row, 16 bits a channel; the pixel comes in the
// lower half

typedef struct {
  v128_t upper, lower;
} Corners;

static inline v128_t swap_halves(v128_t vector) {
  return wasm_i64x2_shuffle(vector, vector, 1, 0);
}

static inline v128_t left_and_right(int left, int right) {
  return wasm_i64x2_shuffle(wasm_i16x8_splat((int16_t)left), wasm_i16x8_splat((int16_t)right), 0, 2);
}

// a + ((b - a) * fraction >> 8) is (a * 256 + (b - a) * fraction) >> 8, which fits 16 unsigned bits
static inline v128_t mix(v128_t a, v128_t b, int fraction) {
  v128_t difference = wasm_i16x8_mul(wasm_i16x8_sub(b, a), wasm_i16x8_splat((int16_t)fraction));
  return wasm_u16x8_shr(wasm_i16x8_add(wasm_i16x8_shl(a, 8), difference), 8);
}

static inline v128_t mix_down_first(Corners corners, int fraction_x, int fraction_y) {
  v128_t row = mix(corners.upper, corners.lower, fraction_y);
  return mix(row, swap_halves(row), fraction_x);
}

static inline v128_t mix_sideways_first(Corners corners, int fraction_x, int fraction_y) {
  v128_t upper = mix(corners.upper, swap_halves(corners.upper), fraction_x);
  v128_t lower = mix(corners.lower, swap_halves(corners.lower), fraction_x);
  return mix(upper, lower, fraction_y);
}

static inline v128_t multiply_high(v128_t a, v128_t b) {
  return wasm_i16x8_shuffle(wasm_u32x4_extmul_low_u16x8(a, b), wasm_u32x4_extmul_high_u16x8(a, b), 1, 3, 5, 7,
                            9, 11, 13, 15);
}

static inline v128_t weigh_7_bits(Corners corners, int fraction_x, int fraction_y) {
  const v128_t to_16_bits = wasm_i16x8_const_splat(257);
  fraction_x >>= 1;
  fraction_y >>= 1;
  v128_t across = left_and_right(128 - fraction_x, fraction_x);
  v128_t upper = multiply_high(wasm_i16x8_mul(corners.upper, to_16_bits),
                               wasm_i16x8_mul(across, wasm_i16x8_splat((int16_t)(128 - fraction_y))));
  v128_t lower = multiply_high(wasm_i16x8_mul(corners.lower, to_16_bits),
                               wasm_i16x8_mul(across, wasm_i16x8_splat((int16_t)fraction_y)));
  v128_t sum = wasm_i16x8_add(upper, lower);
  return wasm_u16x8_shr(wasm_i16x8_add(sum, swap_halves(sum)), 6);
}

static inline v128_t weigh_8_bits(Corners corners, int fraction_x, int fraction_y) {
  int upper_left = (256 - fraction_x) * (256 - fraction_y) >> 8;
  int upper_right = fraction_x * (256 - fraction_y) >> 8;
  int lower_left = (256 - fraction_x) * fraction_y >> 8;
  int lower_right = 256 - upper_left - upper_right - lower_left;
  v128_t sum = wasm_i16x8_add(wasm_i16x8_mul(corners.upper, left_and_right(upper_left, upper_right)),
                              wasm_i16x8_mul(corners.lower, left_and_right(lower_left, lower_right)));
  return wasm_u16x8_shr(wasm_i16x8_add(sum, swap_halves(sum)), 8);
}

static inline v128_t sample(Sampling sampling, Corners corners, int fraction_x, int fraction_y) {
  switch (sampling) {
  case LEVEL: return mix_down_first(corners, fraction_x, fraction_y);
  case SLANTED: return mix_sideways_first(corners, fraction_x, fraction_y);
  case WEIGHTS: return weigh_7_bits(corners, fraction_x, fraction_y);
  default: return weigh_8_bits(corners, fraction_x, fraction_y);
  }
}

// ---- Rows

typedef struct {
  const char *pixels;
  int width, height, stride;
} Bitmap;

// Its edges repeat
static inline Corners corners_at(const Bitmap *bitmap, int x, int y) {
  const uint32_t *upper = (const uint32_t *)(bitmap->pixels + y * bitmap->stride) + x;
  int to_lower = y == bitmap->height - 1 ? bitmap->stride - bitmap->stride * bitmap->height : bitmap->stride;
  const uint32_t *lower = (const uint32_t *)((const char *)upper + to_lower);
  if (x != bitmap->width - 1) {
    return (Corners){wasm_u16x8_load8x8(upper), wasm_u16x8_load8x8(lower)};
  }
  int to_right = 1 - bitmap->width;
  return (Corners){
      wasm_u16x8_extend_low_u8x16(wasm_u32x4_make(upper[0], upper[to_right], 0, 0)),
      wasm_u16x8_extend_low_u8x16(wasm_u32x4_make(lower[0], lower[to_right], 0, 0)),
  };
}

static inline _Bool is_between_columns(const Bitmap *bitmap, int x) {
  return x >= 0 && x >> 16 <= bitmap->width - 2;
}

static inline Sampling choose_sampling(const Bitmap *bitmap, const BlitInfo *info, int x, int count,
                                       _Bool is_wide) {
  if (bitmap->width < 2 || bitmap->height < 2 || bitmap->stride >= 0x8000 || bitmap->stride <= -0x8000) {
    return CORNERS;
  }
  if (count < 4) {
    return WEIGHTS;
  }
  int last_x = x + ((count & ~3) - 1) * info->step_x;
  if (info->step_y == 0 && is_between_columns(bitmap, x) && is_between_columns(bitmap, last_x)) {
    return LEVEL;
  }
  return is_wide ? WEIGHTS : SLANTED;
}

// `is_wide`: 16 bits a channel (RGBI) instead of 8
static inline __attribute__((always_inline)) void draw_row(const BlitInfo *info, SPoint *at, int count,
                                                           void *output, _Bool is_wide, uint32_t opaque) {
  const Bitmap bitmap = {
      .pixels = SBitmapCore_GetBMBaseAddr(info->bitmap),
      .width = FIELD(info->bitmap, BITMAP_WIDTH, int),
      .height = FIELD(info->bitmap, BITMAP_HEIGHT, int),
      .stride = FIELD(info->bitmap, BITMAP_STRIDE, int),
  };
  int x = at->x, y = at->y;
  const Sampling sampling = choose_sampling(&bitmap, info, x, count, is_wide);
  const int in_fours = sampling == LEVEL || sampling == SLANTED ? count & ~3 : count;
  for (int i = 0; i < count; i++, x += info->step_x, y += info->step_y) {
    Corners corners = corners_at(&bitmap, x >> 16, y >> 16);
    v128_t pixel = sample(i < in_fours ? sampling : CORNERS, corners, x >> 8 & 255, y >> 8 & 255);
    if (is_wide) {
      ((uint64_t *)output)[i] = wasm_i64x2_extract_lane(pixel, 0);
    } else {
      ((uint32_t *)output)[i] = wasm_i32x4_extract_lane(wasm_u8x16_narrow_i16x8(pixel, pixel), 0) | opaque;
    }
  }
  at->x = x;
  at->y = y;
}

void CRaster_Blt32to32BA(const BlitInfo *info, SPoint *at, int count, uint32_t *output) {
  draw_row(info, at, count, output, 0, FIELD(info->color, COLOR_IS_TRANSPARENT, uint8_t) ? 0 : 0xff000000u);
}

static inline _Bool is_above_one(int32_t value) {
  return (value < 0 ? -value : value) > 0x10000;
}

void CRaster_Blt32toIBA(const BlitInfo *info, SPoint *at, int count, uint64_t *output) {
  _Bool shrinks = is_above_one(info->scale_x) || is_above_one(info->scale_y) || is_above_one(info->step_x) ||
                  is_above_one(info->step_y);
  if (shrinks && FIELD(info->color, COLOR_STYLE, uint8_t *)[2] & AVERAGES_WHILE_SHRINKING) {
    air_orig_Blt32toIBA(info, at, count, output);
    return;
  }
  draw_row(info, at, count, output, 1, 0);
}

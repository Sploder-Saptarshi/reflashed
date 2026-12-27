// 3D display objects: the perspective bitmap blit (CRaster::Blt32Perspective) for the case movies use most,
// smooth (bilinear) and not repeated, four pixels at a time. AIR's own (air_orig_Blt32Perspective,
// native/retarget/ir-patches.txt) still does the other cases.
//
// For each pixel, u = rint(x / w) and v = rint(y / w) are 16.16 coordinates in the source, kept in [0, max_u]
// and [0, max_v]. The 2 x 2 source pixels from (u >> 16, v >> 16) on are mixed by the next 8 bits of u and v:
//   top = left * (256 - fraction_u) + right * fraction_u, bottom likewise one row down
//   output = (top * (256 - fraction_v) + bottom * fraction_v) >> 16, each channel, into an RGBI
// It stops at the first pixel whose next source row is not before `end` (after it, for a negative stride),
// and stores where it is.
//
// AIR adds dx, dy and dw for every pixel, and this 4 dx for four: a rounding difference far below a source
// pixel. Two pixels whose source pixels are all transparent give 0 without the arithmetic, as 3D objects'
// bitmaps are often mostly empty. AIR's C path took about 11 ns a pixel, its NEON path as SIMD128 about 5.5,
// this one about 3 or less.
#include <stdint.h>
#include <wasm_simd128.h>
#include "../../air_names.h"

typedef struct {  // PerspectiveStepperLocal (armv7)
  float x, y, w, unused_1;
  float dx, dy, dw, unused_2;
  int max_u, max_v;
} Stepper;

enum { OUTPUT_SIZE = 8 };  // an RGBI's bytes

void air_orig_Blt32Perspective(Stepper *stepper, const uint8_t *source, int stride, unsigned count,
                               void *output, _Bool is_smooth, _Bool is_repeated, const uint8_t *end);

// ---- Mixing

// Eight factors: a pixel's four channels on the left (or top), then on the right (or bottom)
#define FACTORS(near, far, pixel)                                                                    \
  wasm_i16x8_shuffle(near, far, 2 * (pixel), 2 * (pixel), 2 * (pixel), 2 * (pixel), 2 * (pixel) + 8, \
                     2 * (pixel) + 8, 2 * (pixel) + 8, 2 * (pixel) + 8)

typedef struct {
  v128_t horizontal, vertical;
} Factors;

static inline v128_t load_two(const uint8_t *first, const uint8_t *second) {
  return wasm_v128_load64_lane(second, wasm_v128_load64_zero(first), 1);
}

// `top` and `bottom`: 16 bits a channel, the left pixel's four and the right's
static inline v128_t mix(v128_t top, v128_t bottom, Factors by) {
  top = wasm_i16x8_mul(top, by.horizontal);
  bottom = wasm_i16x8_mul(bottom, by.horizontal);
  v128_t rows = wasm_i16x8_add(wasm_i64x2_shuffle(top, bottom, 0, 2), wasm_i64x2_shuffle(top, bottom, 1, 3));
  v128_t sum = wasm_i32x4_add(wasm_u32x4_extmul_low_u16x8(rows, by.vertical),
                              wasm_u32x4_extmul_high_u16x8(rows, by.vertical));
  return wasm_u32x4_shr(sum, 16);
}

// Two output pixels from the two source pixels that each has in both rows
static inline v128_t mix_two(v128_t top, v128_t bottom, Factors first, Factors second) {
  return wasm_u16x8_narrow_i32x4(
      mix(wasm_u16x8_extend_low_u8x16(top), wasm_u16x8_extend_low_u8x16(bottom), first),
      mix(wasm_u16x8_extend_high_u8x16(top), wasm_u16x8_extend_high_u8x16(bottom), second));
}

static inline v128_t mix_two_unless_empty(v128_t top, v128_t bottom, Factors first, Factors second) {
  if (!wasm_v128_any_true(wasm_v128_or(top, bottom))) {
    return wasm_i32x4_const_splat(0);
  }
  return mix_two(top, bottom, first, second);
}

// ---- Stepping

typedef struct {
  v128_t x, y, w;
} Position;

static inline v128_t four_steps(float from, float step) {
  return wasm_f32x4_make(from, from + step, from + 2 * step, from + 3 * step);
}

// 16.16
static inline v128_t source_coordinate(v128_t position, v128_t inverse_w, v128_t max) {
  v128_t whole = wasm_i32x4_trunc_sat_f32x4(wasm_f32x4_nearest(wasm_f32x4_mul(position, inverse_w)));
  return wasm_i32x4_max(wasm_i32x4_min(whole, max), wasm_i32x4_const_splat(0));
}

static inline v128_t fraction_of(v128_t coordinate) {
  return wasm_v128_and(wasm_u32x4_shr(coordinate, 8), wasm_i32x4_const_splat(255));
}

static inline v128_t rest_of(v128_t fraction) {
  return wasm_i32x4_sub(wasm_i32x4_const_splat(256), fraction);
}

static void store_position(Stepper *stepper, const Position *at, unsigned pixel) {
  float x[4], y[4], w[4];
  wasm_v128_store(x, at->x);
  wasm_v128_store(y, at->y);
  wasm_v128_store(w, at->w);
  stepper->x = x[pixel];
  stepper->y = y[pixel];
  stepper->w = w[pixel];
}

void CRaster_Blt32Perspective(Stepper *stepper, const uint8_t *source, int stride, unsigned count,
                              void *output, _Bool is_smooth, _Bool is_repeated, const uint8_t *end) {
  if (!is_smooth || is_repeated) {
    air_orig_Blt32Perspective(stepper, source, stride, count, output, is_smooth, is_repeated, end);
    return;
  }
  Position at = {
      four_steps(stepper->x, stepper->dx),
      four_steps(stepper->y, stepper->dy),
      four_steps(stepper->w, stepper->dw),
  };
  const Position step = {
      wasm_f32x4_splat(4 * stepper->dx),
      wasm_f32x4_splat(4 * stepper->dy),
      wasm_f32x4_splat(4 * stepper->dw),
  };
  const v128_t max_u = wasm_i32x4_splat(stepper->max_u), max_v = wasm_i32x4_splat(stepper->max_v);
  const v128_t strides = wasm_i32x4_splat(stride);

  uint8_t *out = output;
  for (unsigned done = 0; done < count; done += 4) {
    v128_t inverse_w = wasm_f32x4_div(wasm_f32x4_const_splat(1), at.w);
    v128_t u = source_coordinate(at.x, inverse_w, max_u), v = source_coordinate(at.y, inverse_w, max_v);
    v128_t offsets = wasm_i32x4_add(wasm_i32x4_mul(wasm_i32x4_shr(v, 16), strides),
                                    wasm_i32x4_shl(wasm_i32x4_shr(u, 16), 2));
    const uint8_t *top[4] = {
        source + wasm_i32x4_extract_lane(offsets, 0),
        source + wasm_i32x4_extract_lane(offsets, 1),
        source + wasm_i32x4_extract_lane(offsets, 2),
        source + wasm_i32x4_extract_lane(offsets, 3),
    };
    v128_t right = fraction_of(u), left = rest_of(right), lower = fraction_of(v), upper = rest_of(lower);
    const Factors factors[4] = {
        {FACTORS(left, right, 0), FACTORS(upper, lower, 0)},
        {FACTORS(left, right, 1), FACTORS(upper, lower, 1)},
        {FACTORS(left, right, 2), FACTORS(upper, lower, 2)},
        {FACTORS(left, right, 3), FACTORS(upper, lower, 3)},
    };

    unsigned drawable = 0, left_over = count - done < 4 ? count - done : 4;
    while (drawable < left_over &&
           (stride > 0 ? top[drawable] + stride < end : top[drawable] + stride > end)) {
      drawable++;
    }
    if (drawable < 4) {  // the last pixels, or the source ends
      for (unsigned i = 0; i < drawable; i++) {
        const uint8_t *bottom = top[i] + stride;
        v128_t pixel = mix_two(load_two(top[i], top[i]), load_two(bottom, bottom), factors[i], factors[i]);
        wasm_v128_store64_lane(out + i * OUTPUT_SIZE, pixel, 0);
      }
      store_position(stepper, &at, drawable);
      return;
    }

    v128_t first = mix_two_unless_empty(load_two(top[0], top[1]), load_two(top[0] + stride, top[1] + stride),
                                        factors[0], factors[1]);
    v128_t second = mix_two_unless_empty(load_two(top[2], top[3]), load_two(top[2] + stride, top[3] + stride),
                                         factors[2], factors[3]);
    wasm_v128_store(out, first);
    wasm_v128_store(out + 2 * OUTPUT_SIZE, second);
    out += 4 * OUTPUT_SIZE;
    at.x = wasm_f32x4_add(at.x, step.x);
    at.y = wasm_f32x4_add(at.y, step.y);
    at.w = wasm_f32x4_add(at.w, step.w);
  }
  store_position(stepper, &at, 0);
}

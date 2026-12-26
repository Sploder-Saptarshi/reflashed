// Radial gradients as Flash Player for Windows draws them. AIR's ARM code drops the fraction of x and y
// before it takes the distance, and estimates square roots with NEON's instructions; Windows adds up the
// squared distance in floats, pixel after pixel, and estimates its root with SSE's rsqrtss and rcpss. Read
// from the 32-bit debug projector; tests/movies/adobe/src/convolve compares them.
// native/retarget/ir-patches.txt renames AIR's.
#include <stdint.h>
#include <wasm_simd128.h>
#include "../../air-names.h"
#include "../fields.h"

typedef struct {
  uint16_t blue, green, red, alpha;
} RGBI;

// RColor
#define COLOR_VALUE 12  // an RGBI
#define COLOR_RASTER 20
#define COLOR_GRADIENT 80
#define RASTER_Y 64

// Its gradient
#define GRADIENT_TYPE 4
#define GRADIENT_MATRIX 36  // to the gradient's square, 16.16
#define GRADIENT_RAMP 148  // 257 colours; 0 if there are none
#define GRADIENT_FLAGS 156
#define GRADIENT_FOCAL_POINT 158  // -256 to 256

enum { RADIAL = 18, FOCAL_RADIAL = 19 };

enum { REFLECT = 4, REPEAT = 8, SPREAD_MASK = 12 };

extern void (*CRaster_fixedMatrixTransformPoint)(const void *matrix, const int *from, int *to);
int SPOINT_Length(const int *point);

static const char *gradient_of(const char *color) {
  return FIELD(color, COLOR_GRADIENT, const char *);
}

static const uint32_t *ramp_of(const char *gradient) {
  return FIELD(gradient, GRADIENT_RAMP, const uint32_t *);
}

static int spread_of(const char *gradient) {
  return FIELD(gradient, GRADIENT_FLAGS, uint8_t) & SPREAD_MASK;
}

static float focal_point(const char *gradient) {
  int point = FIELD(gradient, GRADIENT_FOCAL_POINT, int16_t);
  return point < -250 ? -250 : point > 250 ? 250 : point;
}

// ---- Square roots: rcpss(rsqrtss(x)) of Intel's processors. rsqrtss looks at 10 bits of the fraction and
// the lowest of the exponent, rcpss at 11; both give the middle of that interval to 1/8192 (checked against
// the instructions for every float in 1..4)

static uint32_t roots[2048];  // floats' bits

static double round_to_8192ths(double value) {
  return __builtin_floor(value * 8192 + .5) / 8192;
}

static __attribute__((noinline)) void fill_roots(void) {
  for (int i = 0; i < 2048; i++) {
    double fraction = 1 + ((i & 1023) + .5) / 1024;
    int power = 1 + (i >> 10);
    double inverse_root = 2 * round_to_8192ths(1 / __builtin_sqrt(fraction * power));
    double middle = 1 + (__builtin_floor((inverse_root - 1) * 2048) + .5) / 2048;
    float root = 2 * round_to_8192ths(1 / middle);
    __builtin_memcpy(&roots[i], &root, sizeof root);
  }
}

static inline void prepare_roots(void) {
  if (!roots[0]) {
    fill_roots();
  }
}

// Before there are threads that would fill the table at the same time (threads/helpers.c)
void prepare_radial_gradients(void) {
  prepare_roots();
}

static inline v128_t look_up(const uint32_t *table, v128_t indices) {
  v128_t values = wasm_v128_load32_zero(&table[wasm_i32x4_extract_lane(indices, 0)]);
  values = wasm_v128_load32_lane(&table[wasm_i32x4_extract_lane(indices, 1)], values, 1);
  values = wasm_v128_load32_lane(&table[wasm_i32x4_extract_lane(indices, 2)], values, 2);
  return wasm_v128_load32_lane(&table[wasm_i32x4_extract_lane(indices, 3)], values, 3);
}

// Of numbers from 0 on
static inline v128_t estimate_roots(v128_t x) {
  v128_t exponent = wasm_i32x4_sub(wasm_u32x4_shr(x, 23), wasm_i32x4_const_splat(127));
  v128_t fraction = wasm_v128_and(wasm_u32x4_shr(x, 13), wasm_i32x4_const_splat(1023));
  v128_t is_odd = wasm_v128_and(exponent, wasm_i32x4_const_splat(1));
  v128_t root = look_up(roots, wasm_v128_or(fraction, wasm_i32x4_shl(is_odd, 10)));
  root = wasm_i32x4_add(root, wasm_i32x4_shl(wasm_i32x4_shr(exponent, 1), 23));
  v128_t is_zero = wasm_i32x4_eq(exponent, wasm_i32x4_const_splat(-127));
  return wasm_v128_andnot(root, is_zero);
}

// ---- Other SSE instructions

// minss and maxss: the second operand wins when the first is not a number
static inline v128_t at_most(v128_t values, float limit) {
  return wasm_f32x4_pmin(wasm_f32x4_splat(limit), values);
}

static inline v128_t at_least(v128_t values, float limit) {
  return wasm_f32x4_pmax(wasm_f32x4_splat(limit), values);
}

// cvttss2si: 80000000 for what does not fit
static inline v128_t truncate(v128_t values) {
  v128_t fits = wasm_f32x4_lt(wasm_f32x4_abs(values), wasm_f32x4_const_splat(2147483648.f));
  return wasm_v128_bitselect(wasm_i32x4_trunc_sat_f32x4(values), wasm_i32x4_const_splat(INT32_MIN), fits);
}

// ---- Spans

// Writes four pixels, or the `left` that are left
static inline void put_colors(RGBI *output, const uint32_t *ramp, v128_t indices, int left) {
  v128_t colors = look_up(ramp, indices);
  v128_t first = wasm_u16x8_extend_low_u8x16(colors), second = wasm_u16x8_extend_high_u8x16(colors);
  if (left >= 4) {
    wasm_v128_store(output, first);
    wasm_v128_store(output + 2, second);
    return;
  }
  if (left >= 2) {
    wasm_v128_store(output, first);
    output += 2;
    first = second;
  }
  if (left & 1) {
    wasm_v128_store64_lane(output, first, 0);
  }
}

typedef struct {
  int x, y;  // 24.8
} Point;

static inline Point start_point(const char *color, int x) {
  int y = FIELD(FIELD(color, COLOR_RASTER, const char *), RASTER_Y, int);
  int point[2] = {x << 8, y << 8};
  CRaster_fixedMatrixTransformPoint(gradient_of(color) + GRADIENT_MATRIX, point, point);
  return (Point){point[0], point[1]};
}

// What one pixel to the right adds, in the units of `point * TO_RAMP`: the ramp's 256 colours are a radius
#define TO_RAMP 0x1p-14f

static inline float step_x(const char *gradient) {
  return (FIELD(gradient, GRADIENT_MATRIX, int) >> 8) * TO_RAMP;
}

static inline float step_y(const char *gradient) {
  return (FIELD(gradient, GRADIENT_MATRIX + 4, int) >> 8) * TO_RAMP;
}

// The index is offset + sqrt(square). The square is a polynomial of the second degree, so it goes on by its
// differences. The order of the operations is Flash Player's: any other rounds differently
static void draw_focal_span(const char *gradient, int count, RGBI *output, Point start) {
  const uint32_t *ramp = ramp_of(gradient);
  int spread = spread_of(gradient);
  float focal = focal_point(gradient), inverse = 65536.f / (65536.f - focal * focal);
  float y = start.y * TO_RAMP, x = start.x * TO_RAMP - focal;
  float dy = step_y(gradient), dx = step_x(gradient);

  float second_step = (dx * dx + dy * dy) * inverse;
  float step = second_step + (dy * y + x * dx) * 2 * inverse;
  float square = (y * y + x * x) * inverse;
  float factor = focal * inverse, offset = x * factor / 256, offset_step = factor * dx / 256;
  second_step *= 2;
  square += offset * offset;
  second_step += 2 * (offset_step * offset_step);
  step += offset_step * offset_step;
  step += 2 * offset * offset_step;

  _Bool is_exact = focal < -127 || focal > 127;
  for (; count > 0; count -= 4, output += 4) {
    float squares[4], offsets[4];
    for (int i = 0; i < 4; i++) {
      squares[i] = square;
      offsets[i] = offset;
      offset += offset_step;
      square += step;
      step += second_step;
    }
    v128_t distance = at_least(wasm_v128_load(squares), 0);
    distance = is_exact ? wasm_f32x4_sqrt(distance) : estimate_roots(distance);
    distance = wasm_f32x4_add(distance, wasm_v128_load(offsets));

    v128_t index;
    if (spread) {
      index = truncate(distance);
      if (spread == REFLECT) {  // every other time backwards
        index = wasm_v128_xor(index, wasm_i32x4_shr(wasm_i32x4_shl(index, 23), 31));
      }
      index = wasm_v128_and(index, wasm_i32x4_const_splat(255));
    } else {
      index = wasm_i32x4_trunc_sat_f32x4(at_least(at_most(distance, 256), 0));
    }
    put_colors(output, ramp, index, count);
  }
}

void CRaster_BuildFocalRadialGradientSlab(const char *color, int left, int right, RGBI *output) {
  if (right <= left) {
    return;
  }
  prepare_roots();
  Point start = start_point(color, left);
  if (ramp_of(gradient_of(color))) {
    draw_focal_span(gradient_of(color), right - left, output, start);
  }
}

void CRaster_BuildRadialGradientSlab(const char *color, int left, int right, RGBI *output) {
  int count = right - left;
  if (count < 1) {
    return;
  }
  prepare_roots();
  Point start = start_point(color, left);
  const char *gradient = gradient_of(color);
  const uint32_t *ramp = ramp_of(gradient);
  if (!ramp) {
    return;
  }
  if (spread_of(gradient)) {
    draw_focal_span(gradient, count, output, start);
    return;
  }

  const float smallest = .001f;
  float x = start.x * TO_RAMP, y = start.y * TO_RAMP, dx = step_x(gradient), dy = step_y(gradient);
  float second_step = dy * dy + dx * dx;
  float step = second_step + (dx * x + dy * y) * 2;
  float square = x * x + y * y;
  second_step *= 2;
  for (; count > 0; count -= 4, output += 4) {
    float squares[4];
    for (int i = 0; i < 4; i++) {
      square = square > smallest ? square : smallest;
      squares[i] = square;
      square += step;
      step += second_step;
    }
    v128_t distance = estimate_roots(wasm_v128_load(squares));
    v128_t index = wasm_i32x4_trunc_sat_f32x4(at_least(at_most(distance, 256), smallest));
    put_colors(output, ramp, index, count);
  }
}

// ---- One pixel, on an antialiased edge

static int focal_index(const char *gradient, Point point) {
  double focal = focal_point(gradient) * 0x1p-8, inverse = 1 / (1 - focal * focal);
  double x = point.x * 0x1p-22 - focal, y = point.y * 0x1p-22;
  double offset = x * focal * inverse;
  double index = __builtin_nearbyint((offset + __builtin_sqrt((y * y + x * x) * inverse + offset * offset)) *
                                     256);
  return index > INT32_MIN && index < -(double)INT32_MIN ? (int)index : INT32_MIN;
}

static int spread_index(int index, int spread) {
  switch (spread) {
  case REFLECT: return (index & 256 ? ~index : index) & 255;
  case REPEAT: return index & 255;
  default: return index < 0 ? 0 : index > 256 ? 256 : index;
  }
}

void CRaster_CalcGradientPixel(char *color, int x) {
  Point point = start_point(color, x);
  const char *gradient = gradient_of(color);
  const uint32_t *ramp = ramp_of(gradient);
  if (!ramp) {
    return;
  }
  int index;
  switch (FIELD(gradient, GRADIENT_TYPE, int)) {
  case FOCAL_RADIAL: index = focal_index(gradient, point); break;
  case RADIAL: index = SPOINT_Length((int[]){point.x, point.y}) >> 14; break;
  default: index = (point.x >> 15) + 128; break;  // linear
  }
  v128_t pixel = wasm_i32x4_splat(ramp[spread_index(index, spread_of(gradient))]);
  wasm_v128_store64_lane(color + COLOR_VALUE, wasm_u16x8_extend_low_u8x16(pixel), 0);
}

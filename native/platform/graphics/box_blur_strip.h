// The sliding window of the box blur (box_blur.h) over a strip: several rows side by side, a vector for each
// column.
//
// Pixel i becomes (sum + weight_in * source[i + radius] - weight_out * source[i - radius]) / total, the
// source clamped to the row, where sum is the running sum of the full-weight pixels; then sum += (source[i +
// radius] - source[i - radius])
// << sum_shift. All of AIR's special cases (weights that are powers of two) are this formula. Sums stay under
// 65536.
#pragma once
#include "../threads/helpers.h"
#include "box_blur.h"

#define ALWAYS_INLINE static inline __attribute__((always_inline))

enum { STRIP_BYTES = sizeof(v128_t) };  // of a column

// The vectors are bytes: four pixels, or one channel of sixteen
typedef enum { COLORS, ONE_CHANNEL } StripKind;

// 16 bits for each byte of a column
typedef struct {
  v128_t low, high;
} Wide;

ALWAYS_INLINE Wide widen(v128_t bytes) {
  return (Wide){wasm_u16x8_extend_low_u8x16(bytes), wasm_u16x8_extend_high_u8x16(bytes)};
}

ALWAYS_INLINE Wide add(Wide a, Wide b) {
  return (Wide){wasm_i16x8_add(a.low, b.low), wasm_i16x8_add(a.high, b.high)};
}

ALWAYS_INLINE Wide subtract(Wide a, Wide b) {
  return (Wide){wasm_i16x8_sub(a.low, b.low), wasm_i16x8_sub(a.high, b.high)};
}

ALWAYS_INLINE Wide multiply(Wide a, v128_t factor) {
  return (Wide){wasm_i16x8_mul(a.low, factor), wasm_i16x8_mul(a.high, factor)};
}

ALWAYS_INLINE Wide shift_left(Wide a, uint32_t bits) {
  return (Wide){wasm_i16x8_shl(a.low, bits), wasm_i16x8_shl(a.high, bits)};
}

ALWAYS_INLINE v128_t scale_down(v128_t values, v128_t reciprocal) {
  v128_t low = wasm_i32x4_mul(wasm_u32x4_extend_low_u16x8(values), reciprocal);
  v128_t high = wasm_i32x4_mul(wasm_u32x4_extend_high_u16x8(values), reciprocal);
  return wasm_i16x8_narrow_i32x4(wasm_u32x4_shr(low, 24), wasm_u32x4_shr(high, 24));
}

// By the total weight
ALWAYS_INLINE v128_t divide(Wide sum, v128_t reciprocal, uint32_t shift, StripKind kind) {
  v128_t bytes;
  if (shift) {
    const v128_t low_bytes = wasm_i16x8_const_splat(255);
    bytes = wasm_u8x16_narrow_i16x8(wasm_v128_and(wasm_u16x8_shr(sum.low, shift), low_bytes),
                                    wasm_v128_and(wasm_u16x8_shr(sum.high, shift), low_bytes));
  } else {
    bytes = wasm_u8x16_narrow_i16x8(scale_down(sum.low, reciprocal), scale_down(sum.high, reciprocal));
  }
  if (kind == COLORS) {  // a pixel whose alpha sums to 0 is 0, as in AIR
    v128_t alphas = wasm_i16x8_shuffle(sum.low, sum.high, 3, 3, 7, 7, 11, 11, 15, 15);
    bytes = wasm_v128_andnot(bytes, wasm_i32x4_eq(alphas, wasm_i32x4_const_splat(0)));
  }
  return bytes;
}

ALWAYS_INLINE void store_column(uint8_t *output, v128_t column, int bytes) {
  if (bytes == STRIP_BYTES) {
    wasm_v128_store(output, column);
    return;
  }
  uint8_t copy[STRIP_BYTES];
  wasm_v128_store(copy, column);
  for (int i = 0; i < bytes; i++) {
    output[i] = copy[i];
  }
}

enum { RUN = 16 };

// Whether the columns that enter and leave the window in the next RUN steps are all one and the same. Inside
// a flat area and outside everything they are: the sum then stays, and every step's output is the first one's
ALWAYS_INLINE _Bool is_flat_run(const v128_t *entering, const v128_t *leaving) {
  const v128_t first = leaving[0];
  if (wasm_v128_any_true(wasm_v128_xor(entering[0], first))) {
    return 0;
  }
  v128_t change = wasm_i8x16_splat(0);
  for (int i = 0; i < RUN; i++) {
    change = wasm_v128_or(change, wasm_v128_xor(entering[i], first));
    change = wasm_v128_or(change, wasm_v128_xor(leaving[i], first));
  }
  return !wasm_v128_any_true(change);
}

// `shift` and `kind` are parameters of their own, so that the compiler makes a loop for each case
ALWAYS_INLINE void blur_strip_as(const v128_t *source, uint8_t *output, int step, int bytes, uint32_t width,
                                 const BlurParams *params, uint32_t shift, StripKind kind) {
  const uint32_t radius = params->radius, sum_shift = params->sum_shift;
  const v128_t reciprocal = wasm_i32x4_splat((int)params->reciprocal);
  const v128_t weight_in = wasm_i16x8_splat((short)params->weight_in);
  const v128_t weight_out = wasm_i16x8_splat((short)params->weight_out);

  const Wide first = widen(source[0]);
  Wide sum = multiply(first, wasm_i16x8_splat((short)params->start));
  for (uint32_t i = 0; i < radius; i++) {
    sum = add(sum, shift_left(subtract(widen(source[i]), first), sum_shift));
  }

  v128_t result;
#define STEP(incoming, outgoing)                                                            \
  do {                                                                                      \
    Wide in = widen(incoming), out = widen(outgoing);                                       \
    Wide weighted = subtract(add(sum, multiply(in, weight_in)), multiply(out, weight_out)); \
    result = divide(weighted, reciprocal, shift, kind);                                     \
    store_column(output, result, bytes);                                                    \
    sum = add(sum, shift_left(subtract(in, out), sum_shift));                               \
    output += step;                                                                         \
  } while (0)
  for (uint32_t i = 0; i < radius; i++) {
    STEP(source[i + radius], source[0]);
  }
  // the middle of a one-channel picture in runs, so that flat ones are looked for once each. Colour pictures,
  // flat less often, got slower from looking
  uint32_t i = 0;
  if (kind == ONE_CHANNEL) {
    for (; i + RUN <= params->middle; i += RUN) {
      if (is_flat_run(source + i + params->span, source + i)) {
        STEP(source[i + params->span], source[i]);
        for (int again = 1; again < RUN; again++, output += step) {
          store_column(output, result, bytes);
        }
        continue;
      }
      for (int k = 0; k < RUN; k++) {
        STEP(source[i + k + params->span], source[i + k]);
      }
    }
  }
  for (; i < params->middle; i++) {
    STEP(source[i + params->span], source[i]);
  }
  for (uint32_t i = width - 2 * radius; i < width - radius; i++) {
    STEP(source[width - 1], source[i]);
  }
#undef STEP
}

// `quality` times, the last one into the output: `bytes` of each column, `step` apart. Uses both buffers
ALWAYS_INLINE void blur_strip(v128_t *source, v128_t *spare, uint8_t *output, int step, int bytes,
                              uint32_t width, const BlurParams *params, int quality, StripKind kind) {
  for (int pass = 1; pass <= quality; pass++) {
    _Bool is_last = pass == quality;
    uint8_t *to = is_last ? output : (uint8_t *)spare;
    int to_step = is_last ? step : STRIP_BYTES, to_bytes = is_last ? bytes : STRIP_BYTES;
    if (params->shift) {
      blur_strip_as(source, to, to_step, to_bytes, width, params, params->shift, kind);
    } else if (to_bytes == STRIP_BYTES) {
      blur_strip_as(source, to, to_step, STRIP_BYTES, width, params, 0, kind);
    } else {
      blur_strip_as(source, to, to_step, to_bytes, width, params, 0, kind);
    }
    v128_t *blurred = spare;
    spare = source;
    source = blurred;
  }
}

// ---- A whole picture

typedef struct {
  const uint8_t *source;
  int source_stride;
  uint8_t *output;
  int output_stride;
  uint32_t width;
  BlurParams params;
  _Bool blurs;  // false: the row is too short, it is copied
  int quality;
} BlurJob;

// BoxBlurPass and BoxBlurPassByte: `blur_rows` gets a BlurJob and a band of its rows
ALWAYS_INLINE void blur_in_bands(RowsWork *blur_rows, uint32_t rows_per_band, const uint8_t *source,
                                 int source_stride, uint8_t *output, int output_stride, uint32_t width,
                                 uint32_t height, double blur, int quality) {
  if (!width || !height) {
    return;
  }
  BlurJob job = {source, source_stride, output, output_stride, width, .quality = quality};
  job.blurs = getBlurParams(blur, (int)width, &job.params);
  if (!job.blurs || quality > 0) {
    in_bands(blur_rows, &job, height, rows_per_band, (uint64_t)width * height);
  }
}

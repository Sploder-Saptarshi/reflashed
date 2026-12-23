/* The box blur of BlurFilter, GlowFilter, DropShadowFilter and the bevels: AIR's BoxBlurPass and
 * BoxBlurPassByte (bmpfilters) in SIMD128. AIR's own run one row at a time and write each output pixel into
 * another line (the pass transposes: the horizontal and the vertical blur are the same code), so a
 * full-screen blur misses the cache on every pixel. native/retarget/ir-patches.txt renames AIR's
 * (air_orig_BoxBlurPass) and makes getBlurParams, which picks the integer weights, callable. The pixels are
 * the same as AIR's bit for bit: tests/native/blur.spec.ts compares the two.
 *
 * The window: output i is (sum + weight_in * src[i + radius] - weight_out * src[i - radius]) / total, src
 * clamped to the row, where sum is the running sum of the full-weight pixels; then sum += (src[i + radius] -
 * src[i - radius]) << sum_shift. All of AIR's special cases (weights that are powers of two) are this
 * formula. Channel sums stay under 65536. */
#pragma once
#include <wasm_simd128.h>
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"

void *malloc(size_t);
void free(void *);
void *memset(void *, int, size_t);

/* AIR's struct blur_params_t */
typedef struct {
  uint32_t radius, span;
  uint32_t shift; /* the total weight is 1 << shift, or if 0: */
  uint32_t unused_3, unused_4;
  uint32_t mul; /* 2^24 / total weight */
  uint32_t start; /* the first pixel's weight in the first sum */
  uint32_t sum_shift, weight_in, weight_out;
  uint32_t unused_10, unused_11;
  uint32_t middle; /* how many pixels have the whole window inside the row */
} BlurParams;

_Bool getBlurParams(double blur, int width, BlurParams *p); /* false: the row is too short, it is copied */

/* bytes to 16 bits: the lower eight, and the upper eight */
#define LO(v) wasm_u16x8_extend_low_u8x16(v)
#define HI(v) wasm_u16x8_extend_high_u8x16(v)

/* box_blur_color.c and box_blur_alpha.c, in place of AIR's: blur the rows and turn the picture */
void BoxBlurPass(uint8_t *src, int src_stride, uint8_t *dst, int dst_stride, uint32_t w, uint32_t h,
                 double blur, int quality);
void BoxBlurPassByte(uint8_t *src, int src_stride, uint8_t *dst, int dst_stride, uint32_t w, uint32_t h,
                     double blur, int quality);

/* box_blur_color.c: BoxBlurPass with weights already known. It blurs the rows of a w x h picture and turns
 * it, so dst is h pixels wide */
void reflashed_box_blur(const uint8_t *src, int src_stride, uint8_t *dst, int dst_stride, uint32_t w,
                        uint32_t h, BlurParams p, _Bool on, int quality);

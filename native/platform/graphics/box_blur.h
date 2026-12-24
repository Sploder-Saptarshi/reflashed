// The box blur of BlurFilter, GlowFilter, DropShadowFilter and the bevels: AIR's BoxBlurPass and
// BoxBlurPassByte (module bmpfilters) in SIMD128. AIR's own run one row at a time and write each output pixel
// into another line (a pass turns the picture: the horizontal and the vertical blur are the same code), so a
// full-screen blur misses the cache on every pixel. native/retarget/ir-patches.txt renames AIR's
// (air_orig_BoxBlurPass) and makes getBlurParams, which picks the integer weights, callable. The pixels are
// the same as AIR's bit for bit: tests/native/blur.spec.ts compares the two.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <wasm_simd128.h>
#include "../../air-names.h"

void *malloc(size_t size);
void free(void *memory);
void *memset(void *memory, int value, size_t size);

// AIR's struct blur_params_t
typedef struct {
  uint32_t radius, span;
  uint32_t shift;  // the total weight is 1 << shift, or if 0:
  uint32_t unused_3, unused_4;
  uint32_t reciprocal;  // 2^24 / total weight
  uint32_t start;  // the first pixel's weight in the first sum
  uint32_t sum_shift, weight_in, weight_out;
  uint32_t unused_10, unused_11;
  uint32_t middle;  // how many pixels have the whole window inside the row
} BlurParams;

// False: the row is too short, it is copied
_Bool getBlurParams(double blur, int width, BlurParams *params);

// box_blur_color.c and box_blur_alpha.c, in place of AIR's: blur the rows and turn the picture
void BoxBlurPass(uint8_t *source, int source_stride, uint8_t *output, int output_stride, uint32_t width,
                 uint32_t height, double blur, int quality);
void BoxBlurPassByte(uint8_t *source, int source_stride, uint8_t *output, int output_stride, uint32_t width,
                     uint32_t height, double blur, int quality);

// box_blur_color.c: BoxBlurPass with weights already known. The output is `height` pixels wide; NULL: it is
// copied
void reflashed_box_blur(const uint8_t *source, int source_stride, uint8_t *output, int output_stride,
                        uint32_t width, uint32_t height, const BlurParams *params, int quality);

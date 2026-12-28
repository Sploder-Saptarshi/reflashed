// ColorMatrixFilter with a matrix whose rows stay in 16 bits (GenerateOptimizedMatrix sets `is_fixed`):
// nearly every one. AIR's ARM code works in 32 bits a pixel at a time; Flash Player on Intel works in SSE's
// 16 bits, two pixels at a time, and rounds differently. Translucent pixels show it: gray of a pixel with
// alpha 13 is C9 there and D7 on ARM. This is the Intel way, read from Flash Player 35's x86_64 code; the
// rounding (+ 2) is from Windows, checked against the Windows projector (tests/movies/adobe/src/colormatrix).
// native/retarget/ir-patches.txt renames AIR's function.
//
// output = (sum of (channel * 128 * k) >> 16, k = matrix * 2048, + 2) >> 2, in 16 bits; coefficients out of
// range or NaN are 0. The premultiplied source is divided by its alpha with one bit less than UnMultiplyColor
// keeps, except in the last width % 4 pixels of a row, which use UnMultiplyColor.
#include "../../air_names.h"
#include "canvas.h"
#include "pixels.h"

typedef struct {
  char base[40];
  float matrix[20];  // red, green, blue, alpha: what each gets of red, green, blue, alpha and 1
  _Bool is_fixed, is_alpha_only, field_122;
  int fixed[20];
} ColorMatrixFilter;

_Static_assert(__builtin_offsetof(ColorMatrixFilter, fixed) == 124, "ColorMatrixFilter");

_Bool air_orig_ColorMatrixThread(const ColorMatrixFilter *filter, Canvas *source, const SRect *source_rect,
                                 Canvas *output, const SRect *output_rect, double *a5, const SRect *a6,
                                 double *a7, SRect *a8);
_Bool ClipSourceAndDestRects(int width, int height, Canvas *output, SRect *source_rect, SRect *output_rect);
long lrint(double value);

// ---- The matrix

// What red, green, blue, alpha and 1 add to each channel of two pixels
typedef struct {
  v128_t red, green, blue, alpha, one;
} Columns;

// Two pixels' channels are blue, green, red, alpha
static inline v128_t for_two_pixels(int red, int green, int blue, int alpha) {
  return wasm_i16x8_make((short)blue, (short)green, (short)red, (short)alpha, (short)blue, (short)green,
                         (short)red, (short)alpha);
}

static v128_t column_of(const ColorMatrixFilter *filter, int column) {
  const int *fixed = filter->fixed + column;
  return for_two_pixels(fixed[0], fixed[5], fixed[10], fixed[15]);
}

static int offset_of(const ColorMatrixFilter *filter, int row) {
  float value = filter->matrix[5 * row + 4] * 4;
  _Bool is_nan = value != value;
  return (short)((is_nan ? 0 : (int)__builtin_rintf(value)) + 2);
}

static Columns columns_of(const ColorMatrixFilter *filter) {
  return (Columns){
      .red = column_of(filter, 0),
      .green = column_of(filter, 1),
      .blue = column_of(filter, 2),
      .alpha = column_of(filter, 3),
      .one = for_two_pixels(offset_of(filter, 0), offset_of(filter, 1), offset_of(filter, 2),
                            offset_of(filter, 3)),
  };
}

static uint32_t to_byte(float value) {
  int whole = (int)lrint(value);
  return whole > 255 ? 255 : whole < 0 ? 0 : (uint32_t)whole;
}

// What a transparent pixel becomes
static uint32_t transparent_result(const ColorMatrixFilter *filter, _Bool premultiplies) {
  const float *matrix = filter->matrix;
  uint32_t red_and_green = to_byte(matrix[4]) + to_byte(matrix[9]);  // added in one place: Adobe's slip
  uint32_t color = (red_and_green << 16) + to_byte(matrix[14]) + 0xff000000u;
  return premultiplies ? PreMultiplyColor(color, to_byte(matrix[19])) : color;
}

// ---- Two pixels

#define ALPHA_255 wasm_i16x8_const(0, 0, 0, 255, 0, 0, 0, 255)
#define SPLAT_CHANNEL(pixels, channel)                                                             \
  wasm_i16x8_shuffle(pixels, pixels, channel, channel, channel, channel, channel + 4, channel + 4, \
                     channel + 4, channel + 4)

static inline v128_t multiply_high(v128_t a, v128_t b) {
  return wasm_i16x8_shuffle(wasm_i32x4_extmul_low_i16x8(a, b), wasm_i32x4_extmul_high_i16x8(a, b), 1, 3, 5, 7,
                            9, 11, 13, 15);
}

static inline _Bool are_opaque(v128_t pixels) {
  const v128_t colors = wasm_i16x8_const(-1, -1, -1, 0, -1, -1, -1, 0);
  return wasm_i16x8_all_true(wasm_v128_or(wasm_i16x8_eq(pixels, ALPHA_255), colors));
}

// Divided by alpha, times 128
static inline v128_t unmultiply(v128_t pixels) {
  uint32_t first = unmultiplyTable[wasm_u16x8_extract_lane(pixels, 3)];
  uint32_t second = unmultiplyTable[wasm_u16x8_extract_lane(pixels, 7)];
  v128_t factors = wasm_i16x8_make(first, first, first, first >> 16 | 256, second, second, second,
                                   second >> 16 | 256);
  return wasm_u16x8_shr(wasm_i16x8_add(wasm_i16x8_mul(pixels, factors), wasm_i16x8_const_splat(127)), 1);
}

static inline v128_t premultiply(v128_t pixels, v128_t alphas) {
  v128_t product = wasm_i16x8_mul(pixels, alphas);
  product = wasm_i16x8_add(product, wasm_u16x8_shr(product, 8));
  return wasm_u16x8_shr(wasm_i16x8_add(product, wasm_i16x8_const_splat(1)), 8);
}

static inline v128_t transform(v128_t pixels, const Columns *by, _Bool is_premultiplied,
                               _Bool premultiplies) {
  v128_t source = is_premultiplied && !are_opaque(pixels) ? unmultiply(pixels) : wasm_i16x8_shl(pixels, 7);
  v128_t sum = wasm_i16x8_add(by->one, multiply_high(SPLAT_CHANNEL(source, 2), by->red));
  sum = wasm_i16x8_add(sum, multiply_high(SPLAT_CHANNEL(source, 1), by->green));
  sum = wasm_i16x8_add(sum, multiply_high(SPLAT_CHANNEL(source, 0), by->blue));
  sum = wasm_i16x8_add(sum, multiply_high(SPLAT_CHANNEL(source, 3), by->alpha));
  sum = wasm_i16x8_max(wasm_i16x8_shr(sum, 2), wasm_i16x8_const_splat(0));
  sum = wasm_i16x8_min(sum, wasm_i16x8_const_splat(255));
  v128_t opaque = wasm_v128_or(sum, ALPHA_255);
  return premultiplies ? premultiply(opaque, SPLAT_CHANNEL(sum, 3)) : opaque;
}

// ---- The filter

static inline _Bool is_known(const Canvas *canvas) {
  return canvas->type[0] == PLAIN_CANVAS || canvas->type[0] == PREMULTIPLIED_CANVAS;
}

static inline _Bool lock(Canvas *canvas) {
  return canvas->methods[CANVAS_LOCK](canvas);
}

_Bool ColorMatrixFilter_PerformFilterThread(const ColorMatrixFilter *filter, Canvas *source_canvas,
                                            const SRect *whole_source_rect, Canvas *output_canvas,
                                            const SRect *whole_output_rect, double *a5, const SRect *a6,
                                            double *a7, SRect *a8) {
  if (!source_canvas || !output_canvas || filter->is_alpha_only || !filter->is_fixed) {
    return air_orig_ColorMatrixThread(filter, source_canvas, whole_source_rect, output_canvas,
                                      whole_output_rect, a5, a6, a7, a8);
  }
  SRect source_rect = *whole_source_rect, output_rect = *whole_output_rect;
  if (!ClipSourceAndDestRects(source_canvas->width[0], source_canvas->height[0], output_canvas, &source_rect,
                              &output_rect)) {
    return 1;
  }
  if (!is_known(source_canvas) || !is_known(output_canvas)) {
    return 0;
  }
  if (!lock(output_canvas) || !lock(source_canvas)) {
    return 1;
  }
  int source_stride, output_stride;
  const uint32_t *source = (const uint32_t *)CalcStartOffset(source_canvas, &source_rect, &source_stride);
  uint32_t *output = (uint32_t *)CalcStartOffset(output_canvas, &output_rect, &output_stride);
  if (!source || !output) {
    return 0;
  }
  source_stride >>= 2;
  output_stride >>= 2;

  const _Bool is_premultiplied = source_canvas->type[0] == PREMULTIPLIED_CANVAS;
  const _Bool premultiplies = output_canvas->type[0] == PREMULTIPLIED_CANVAS;
  const Columns by = columns_of(filter);
  const uint32_t transparent = transparent_result(filter, premultiplies);
  const v128_t two_transparent = wasm_u16x8_extend_low_u8x16(wasm_i32x4_splat((int)transparent));
  const int width = output_rect.right - output_rect.left, height = output_rect.bottom - output_rect.top;
  for (int y = 0; y < height; y++, source += source_stride, output += output_stride) {
    int x = 0;
    // flat areas repeat four pixels for long stretches: the last four and what they became
    v128_t before = wasm_i32x4_splat(0);
    v128_t became = wasm_i32x4_splat((int)transparent);
    for (; x + 4 <= width; x += 4) {
      v128_t pixels = wasm_v128_load(source + x);
      if (!wasm_v128_any_true(wasm_v128_xor(pixels, before))) {
        wasm_v128_store(output + x, became);
        continue;
      }
      before = pixels;
      v128_t first = wasm_u16x8_extend_low_u8x16(pixels), second = wasm_u16x8_extend_high_u8x16(pixels);
      first = wasm_v128_any_true(first) ? transform(first, &by, is_premultiplied, premultiplies)
                                        : two_transparent;
      second = wasm_v128_any_true(second) ? transform(second, &by, is_premultiplied, premultiplies)
                                          : two_transparent;
      became = wasm_u8x16_narrow_i16x8(first, second);
      wasm_v128_store(output + x, became);
    }
    for (; x < width; x++) {
      if (!source[x]) {
        output[x] = transparent;
        continue;
      }
      uint32_t color = is_premultiplied ? UnMultiplyColor(source[x]) : source[x];
      v128_t pixel = transform(wasm_u16x8_extend_low_u8x16(wasm_i32x4_splat((int)color)), &by, 0,
                               premultiplies);
      wasm_v128_store32_lane(output + x, wasm_u8x16_narrow_i16x8(pixel, pixel), 0);
    }
  }
  return 1;
}

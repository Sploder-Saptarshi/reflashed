// The loops of DropShadowFilter::PerformFilterThread (shadows, glows, bevels and their gradient forms) that
// turn the blurred alpha into pixels, four pixels at a time. AIR's look at one pixel at a time and ask the
// filter its type again at each change. native/retarget/ir-patches.txt calls these in place of all six loop
// nests, with the values AIR's setup worked out; every pixel is AIR's
// (tests/movies/corpus/src/filt_shadow_exact.hx).

#include "../../air_names.h"
#include "../threads/helpers.h"
#include "canvas.h"
#include "pixels.h"

typedef struct DropShadowFilter DropShadowFilter;

struct DropShadowFilter {
  int (*const *methods)(const DropShadowFilter *);
  char base[64];
  int strength;  // 8.8
  char fields[17];
  _Bool is_inner;
  _Bool is_outer;  // a knockout of a type that is only inner does not have it
  _Bool is_bevel;  // takes the difference of two samples of the alpha
  _Bool is_composited;  // an outer one: its colours go over what the output has
  char more[87];
  uint32_t gradient[256];
};

enum { TYPE_METHOD = 6, GRADIENT_GLOW = 4, GRADIENT_BEVEL = 7 };

_Static_assert(__builtin_offsetof(DropShadowFilter, strength) == 68, "DropShadowFilter");
_Static_assert(__builtin_offsetof(DropShadowFilter, is_inner) == 89, "DropShadowFilter");
_Static_assert(__builtin_offsetof(DropShadowFilter, is_bevel) == 91, "DropShadowFilter");
_Static_assert(__builtin_offsetof(DropShadowFilter, is_composited) == 92, "DropShadowFilter");
_Static_assert(__builtin_offsetof(DropShadowFilter, gradient) == 180, "DropShadowFilter");

// The colour of each value of the alpha (a bevel's is the difference of two: -255 to 255), worked out when
// first seen
typedef struct {
  const DropShadowFilter *filter;
  uint32_t over, under;  // the colour for a positive value, and for a negative one
  _Bool is_gradient;
  uint32_t mask;  // the graded loops keep a byte of the alpha; the others pass the number as it is
  uint32_t colors[511];
  uint8_t is_known[511];
} Palette;

static void palette_start(Palette *palette, const DropShadowFilter *filter, uint32_t over, uint32_t under) {
  int type = filter->methods[TYPE_METHOD](filter);
  palette->filter = filter;
  palette->over = over;
  palette->under = under;
  palette->is_gradient = type == GRADIENT_GLOW || type == GRADIENT_BEVEL;
  palette->mask = 255;
  __builtin_memset(palette->is_known, 0, sizeof palette->is_known);
}

// min((strength * value) >> 8, 255) as AIR computes it, in 32 bits that may wrap
static inline uint32_t strengthened(int strength, int value) {
  int alpha = (int)((uint32_t)strength * (uint32_t)value) >> 8;
  return (uint32_t)(alpha < 255 ? alpha : 255);
}

__attribute__((noinline)) static uint32_t color_of(const Palette *palette, int value) {
  const DropShadowFilter *filter = palette->filter;
  if (palette->is_gradient) {
    int index = (int)((uint32_t)filter->strength * (uint32_t)value) >> 8;
    if (filter->is_bevel) {
      index = (index + 256) / 2;
    }
    return filter->gradient[index < 0 ? 0 : index > 255 ? 255 : index];
  }
  if (value >= 0) {
    return PreMultiplyColor(palette->over, strengthened(filter->strength, value) & palette->mask);
  }
  return PreMultiplyColor(palette->under, strengthened(filter->strength, -value) & palette->mask);
}

static inline uint32_t palette_color(Palette *palette, int value) {
  unsigned i = (unsigned)(value + 255);
  if (!palette->is_known[i]) {
    palette->colors[i] = color_of(palette, value);
    palette->is_known[i] = 1;
  }
  return palette->colors[i];  // NOLINT(clang-analyzer-core.uninitialized.UndefReturn): written when known
}

static inline v128_t palette_colors(Palette *palette, v128_t values) {
  int value = wasm_i32x4_extract_lane(values, 0);
  if (wasm_i32x4_all_true(wasm_i32x4_eq(values, wasm_i32x4_splat(value)))) {
    return wasm_i32x4_splat((int)palette_color(palette, value));
  }
  return wasm_i32x4_make(palette_color(palette, value),
                         palette_color(palette, wasm_i32x4_extract_lane(values, 1)),
                         palette_color(palette, wasm_i32x4_extract_lane(values, 2)),
                         palette_color(palette, wasm_i32x4_extract_lane(values, 3)));
}

// ---- Sampling the alpha between its pixels

// The weights of a pixel, the one to its right, the one below and the one below and right, in 256ths
typedef struct {
  uint32_t here, right, below, below_right;
} Weights;

static inline uint32_t blend(const uint8_t *alpha, int width, Weights weights) {
  return (weights.here * alpha[0] + weights.right * alpha[1] + weights.below * alpha[width] +
          weights.below_right * alpha[width + 1]) >>
         8;
}

// Four alpha values, each in 32 bits
static inline v128_t load_alpha(const uint8_t *alpha) {
  return wasm_u32x4_extend_low_u16x8(wasm_u16x8_extend_low_u8x16(wasm_v128_load32_zero(alpha)));
}

typedef struct {
  v128_t here, right, below, below_right;
} Samples;

static inline Samples load_samples(const uint8_t *alpha, int width) {
  return (Samples){load_alpha(alpha), load_alpha(alpha + 1), load_alpha(alpha + width),
                   load_alpha(alpha + width + 1)};
}

static inline v128_t blend4(Samples s, Weights weights) {
  v128_t sum = wasm_i32x4_add(wasm_i32x4_mul(s.here, wasm_i32x4_splat((int)weights.here)),
                              wasm_i32x4_mul(s.right, wasm_i32x4_splat((int)weights.right)));
  sum = wasm_i32x4_add(sum, wasm_i32x4_mul(s.below, wasm_i32x4_splat((int)weights.below)));
  sum = wasm_i32x4_add(sum, wasm_i32x4_mul(s.below_right, wasm_i32x4_splat((int)weights.below_right)));
  return wasm_u32x4_shr(sum, 8);
}

// Where all four are the same, AIR takes that value as it is
static inline v128_t blend_or_flat4(Samples s, Weights weights) {
  v128_t is_flat = wasm_v128_and(wasm_i32x4_eq(s.here, s.right), wasm_i32x4_eq(s.here, s.below));
  is_flat = wasm_v128_and(is_flat, wasm_i32x4_eq(s.here, s.below_right));
  return wasm_v128_bitselect(s.here, blend4(s, weights), is_flat);
}

static inline uint32_t blend_or_flat(const uint8_t *alpha, int width, Weights weights) {
  _Bool is_flat = alpha[0] == alpha[1] && alpha[0] == alpha[width] && alpha[0] == alpha[width + 1];
  return is_flat ? alpha[0] : blend(alpha, width, weights);
}

// ---- A bevel's two samples, at two distances from the pixel

// One row of one of the two: `at` is its first pixel, and only columns first to end - 1 are inside the alpha
typedef struct {
  int at, first, end;
} Span;

static Span span_of(int row, int x, int y, int alpha_width, int alpha_height, int limit_x, int width) {
  int line = row + y;
  if (line < 0 || line + 1 >= alpha_height) {
    return (Span){0, 0, 0};
  }
  int first = x < 0 ? -x : 0;
  int end = limit_x - x;
  end = end < width ? end : width;
  return (Span){alpha_width * line + x, first, end > first ? end : first};
}

static inline uint32_t sample(const uint8_t *alpha, int alpha_width, Span span, int column, Weights weights) {
  return column >= span.first && column < span.end ? blend(alpha + span.at + column, alpha_width, weights)
                                                   : 0;
}

// Four columns: all inside, all outside, or some of each
static inline v128_t sample4(const uint8_t *alpha, int alpha_width, Span span, int column, Weights weights) {
  if (column >= span.first && column + 4 <= span.end) {
    return blend4(load_samples(alpha + span.at + column, alpha_width), weights);
  }
  if (column + 4 <= span.first || column >= span.end) {
    return wasm_i32x4_splat(0);
  }
  return wasm_i32x4_make(sample(alpha, alpha_width, span, column, weights),
                         sample(alpha, alpha_width, span, column + 1, weights),
                         sample(alpha, alpha_width, span, column + 2, weights),
                         sample(alpha, alpha_width, span, column + 3, weights));
}

// ---- The values of four pixels

// What a bevel reads in one row: the alpha, and where its two samples are
typedef struct {
  const uint8_t *alpha;
  int alpha_width;
  Weights weights, first;  // `first`: of the sample that is subtracted from
  Span one, two;
} Bevel;

// The difference of the two samples, -255 to 255
static inline v128_t difference4(const Bevel *bevel, int column) {
  v128_t one = sample4(bevel->alpha, bevel->alpha_width, bevel->one, column, bevel->first);
  return wasm_i32x4_sub(one, sample4(bevel->alpha, bevel->alpha_width, bevel->two, column, bevel->weights));
}

static inline int difference(const Bevel *bevel, int column) {
  int one = (int)sample(bevel->alpha, bevel->alpha_width, bevel->one, column, bevel->first);
  return one - (int)sample(bevel->alpha, bevel->alpha_width, bevel->two, column, bevel->weights);
}

// The values of a row: of one sample at the pixel itself, or (`bevel` is set) of the difference of two
static inline v128_t values4(const Bevel *bevel, const uint8_t *row, int column, _Bool is_bevel) {
  if (is_bevel) {
    return difference4(bevel, column);
  }
  return blend_or_flat4(load_samples(row + column, bevel->alpha_width), bevel->weights);
}

static inline int value_of(const Bevel *bevel, const uint8_t *row, int column, _Bool is_bevel) {
  if (is_bevel) {
    return difference(bevel, column);
  }
  return (int)blend_or_flat(row + column, bevel->alpha_width, bevel->weights);
}

// ---- Eight pixels in 16 bits, where the weights add up to little enough that no sum wraps

static inline _Bool fits_16_bits(Weights weights) {
  return (uint64_t)weights.here + weights.right + weights.below + weights.below_right <= 257;
}

// blend4 of eight pixels
static inline v128_t blend8(const uint8_t *alpha, int width, Weights weights) {
  v128_t sum = wasm_i16x8_mul(wasm_u16x8_load8x8(alpha), wasm_i16x8_splat((int16_t)weights.here));
  sum = wasm_i16x8_add(
      sum, wasm_i16x8_mul(wasm_u16x8_load8x8(alpha + 1), wasm_i16x8_splat((int16_t)weights.right)));
  sum = wasm_i16x8_add(
      sum, wasm_i16x8_mul(wasm_u16x8_load8x8(alpha + width), wasm_i16x8_splat((int16_t)weights.below)));
  sum = wasm_i16x8_add(sum, wasm_i16x8_mul(wasm_u16x8_load8x8(alpha + width + 1),
                                           wasm_i16x8_splat((int16_t)weights.below_right)));
  return wasm_u16x8_shr(sum, 8);
}

static inline v128_t blend_or_flat8(const uint8_t *alpha, int width, Weights weights) {
  v128_t here = wasm_u16x8_load8x8(alpha);
  v128_t is_flat = wasm_v128_and(wasm_i16x8_eq(here, wasm_u16x8_load8x8(alpha + 1)),
                                 wasm_i16x8_eq(here, wasm_u16x8_load8x8(alpha + width)));
  is_flat = wasm_v128_and(is_flat, wasm_i16x8_eq(here, wasm_u16x8_load8x8(alpha + width + 1)));
  return wasm_v128_bitselect(here, blend8(alpha, width, weights), is_flat);
}

// False: the eight columns are partly inside the alpha
static inline _Bool sample8(const Bevel *bevel, Span span, int column, Weights weights, v128_t *values) {
  if (column >= span.first && column + 8 <= span.end) {
    *values = blend8(bevel->alpha + span.at + column, bevel->alpha_width, weights);
    return 1;
  }
  *values = wasm_i16x8_splat(0);
  return column + 8 <= span.first || column >= span.end;
}

// values4 of eight pixels, in two vectors. False: take them four at a time
static inline _Bool values8(const Bevel *bevel, const uint8_t *row, int column, _Bool is_bevel,
                            v128_t values[2]) {
  v128_t all;
  if (is_bevel) {
    v128_t one, two;
    if (!sample8(bevel, bevel->one, column, bevel->first, &one) ||
        !sample8(bevel, bevel->two, column, bevel->weights, &two)) {
      return 0;
    }
    all = wasm_i16x8_sub(one, two);
  } else {
    all = blend_or_flat8(row + column, bevel->alpha_width, bevel->weights);
  }
  values[0] = wasm_i32x4_extend_low_i16x8(all);
  values[1] = wasm_i32x4_extend_high_i16x8(all);
  return 1;
}

// The setup of a bevel's row
static inline void spans_of(Bevel *bevel, int row, int x1, int y1, int x2, int y2, int alpha_height,
                            int limit_x, int width) {
  bevel->one = span_of(row, x1, y1, bevel->alpha_width, alpha_height, limit_x, width);
  bevel->two = span_of(row, x2, y2, bevel->alpha_width, alpha_height, limit_x, width);
}

static inline Weights weights_of(int here, int right, int below, int below_right) {
  return (Weights){here, right, below, below_right};
}

// ---- Putting a colour into the output

// Over what is there, as AIR's loops add premultiplied pixels
static inline v128_t over4(v128_t color, v128_t below) {
  v128_t low = wasm_i32x4_splat(0x00ff00ff), high = wasm_i32x4_splat((int)0xff00ff00);
  v128_t rest = wasm_i32x4_sub(wasm_i32x4_splat(256), wasm_u32x4_shr(color, 24));
  v128_t rb = wasm_i32x4_mul(wasm_v128_and(below, low), rest);
  v128_t ag = wasm_i32x4_mul(wasm_v128_and(wasm_u32x4_shr(below, 8), low), rest);
  rb = wasm_i32x4_add(wasm_v128_and(wasm_u32x4_shr(rb, 8), low), wasm_v128_and(color, low));
  ag = wasm_i32x4_add(wasm_v128_and(ag, high), wasm_v128_and(color, high));
  return wasm_v128_or(rb, ag);
}

static inline uint32_t over(uint32_t color, uint32_t below) {
  uint32_t rest = 256 - (color >> 24);
  uint32_t rb = (below & 0x00ff00ff) * rest, ag = (below >> 8 & 0x00ff00ff) * rest;
  return (((rb >> 8) & 0x00ff00ff) + (color & 0x00ff00ff)) | ((ag & 0xff00ff00) + (color & 0xff00ff00));
}

// PreMultiplyColor on four pixels, each with its own alpha (0 to 255): every channel times alpha / 255,
// rounded
static inline v128_t premultiply4(v128_t color, v128_t alpha) {
  v128_t times = wasm_v128_or(alpha, wasm_i32x4_shl(alpha, 16));
  v128_t low = wasm_i16x8_mul(wasm_v128_and(color, wasm_i32x4_splat(0x00ff00ff)), times);
  v128_t high = wasm_i16x8_mul(wasm_u16x8_shr(color, 8), times);
  v128_t half = wasm_i16x8_splat(128), below_half = wasm_i16x8_splat(127);
  low = wasm_i16x8_add(wasm_i16x8_add(low, half), wasm_u16x8_shr(wasm_i16x8_add(low, below_half), 8));
  high = wasm_i16x8_add(wasm_i16x8_add(high, half), wasm_u16x8_shr(wasm_i16x8_add(high, below_half), 8));
  return wasm_v128_or(wasm_u16x8_shr(low, 8), wasm_v128_and(high, wasm_i32x4_splat((int)0xff00ff00)));
}

// A knockout's colour: cut to the source bitmap's alpha, or over what the output has with that alpha kept.
// Outside the bitmap there is nothing.
typedef struct {
  const uint32_t *source;  // the row of the source bitmap, or null: the row is outside it
  int left, width;  // the column of the source that column 0 is, and the source's width
  _Bool is_cut;
  _Bool is_by_four;  // not where the output is 1 to 3 pixels after the source: each write is then read back
} Knockout;

static inline Knockout knockout_row(const DropShadowFilter *filter, const uint32_t *source,
                                    const uint32_t *output, const SRect *area, int line, int source_width,
                                    int source_height) {
  int y = area->top + line;
  uintptr_t ahead = (uintptr_t)output - (uintptr_t)source;
  return (Knockout){y > -1 && y < source_height ? source : 0, area->left, source_width,
                    !filter->is_outer || filter->is_inner, ahead == 0 || ahead >= 4 * sizeof *output};
}

static inline void store_knockout(uint32_t *output, const Knockout *row, int x, uint32_t color) {
  int column = row->left + x;
  if (column < 0 || column >= row->width) {
    output[x] = 0;
  } else if (row->is_cut) {
    output[x] = PreMultiplyColor(color, row->source[x] >> 24);
  } else {
    uint32_t below = output[x], alpha = below >> 24;
    output[x] = alpha == 255 ? over(color, below)
                             : PreMultiplyColor(over(color, UnMultiplyColor(below) | 0xff000000), alpha);
  }
}

// Which of four output pixels are opaque, if the others are all zero: those stay zero whatever goes over them
static inline _Bool is_opaque_or_empty(v128_t pixels, v128_t *is_opaque) {
  *is_opaque = wasm_u32x4_ge(pixels, wasm_i32x4_splat((int)0xff000000));
  return wasm_i32x4_all_true(wasm_v128_or(*is_opaque, wasm_i32x4_eq(pixels, wasm_i32x4_splat(0))));
}

static inline void store_knockout4(uint32_t *output, const Knockout *row, int x, v128_t colors) {
  int column = row->left + x;
  if (row->is_by_four && column >= 0 && column <= row->width - 4) {
    if (row->is_cut) {
      v128_t alpha = wasm_u32x4_shr(wasm_v128_load(row->source + x), 24);
      wasm_v128_store(output + x, premultiply4(colors, alpha));
      return;
    }
    v128_t below = wasm_v128_load(output + x), is_opaque;
    if (is_opaque_or_empty(below, &is_opaque)) {
      wasm_v128_store(output + x, wasm_v128_and(over4(colors, below), is_opaque));
      return;
    }
  }
  uint32_t each[4];
  wasm_v128_store(each, colors);
  for (int i = 0; i < 4; i++) {
    store_knockout(output, row, x + i, each[i]);
  }
}

// Sixteen pixels of a knockout whose colour is none at once: true where that leaves the output as it is, or
// has been done to it. Not pixels that are partly transparent: AIR's way there and back rounds them.
static inline _Bool knock_out_nothing16(uint32_t *output, const Knockout *row, int x) {
  int column = row->left + x;
  if (!row->is_by_four || column < 0 || column > row->width - 16) {
    return 0;
  }
  if (row->is_cut) {
    __builtin_memset(output + x, 0, 16 * sizeof *output);
    return 1;
  }
  v128_t is_opaque;
  for (int i = 0; i < 16; i += 4) {
    if (!is_opaque_or_empty(wasm_v128_load(output + x + i), &is_opaque)) {
      return 0;
    }
  }
  return 1;
}

// The one value the sixteen pixels from here sample, or -1. Reads what blend4 of them reads.
static inline int flat_alpha16(const uint8_t *alpha, int width) {
  v128_t first = wasm_i8x16_splat((int8_t)alpha[0]);
  v128_t is_flat = wasm_v128_and(wasm_i8x16_eq(wasm_v128_load(alpha), first),
                                 wasm_i8x16_eq(wasm_v128_load(alpha + 1), first));
  is_flat = wasm_v128_and(is_flat, wasm_i8x16_eq(wasm_v128_load(alpha + width), first));
  is_flat = wasm_v128_and(is_flat, wasm_i8x16_eq(wasm_v128_load(alpha + width + 1), first));
  return wasm_i8x16_all_true(is_flat) ? alpha[0] : -1;
}

// The same for one of a bevel's samples: outside the alpha it is 0
static inline int flat_sample16(const Bevel *bevel, Span span, int column) {
  if (column + 16 <= span.first || column >= span.end) {
    return 0;
  }
  if (column < span.first || column + 16 > span.end) {
    return -1;
  }
  return flat_alpha16(bevel->alpha + span.at + column, bevel->alpha_width);
}

// Whether the values of sixteen pixels are all one value, and that one's colour is none. A bevel's two
// samples have the same four weights, so equal flat ones differ by 0.
static inline _Bool is_blank16(Palette *palette, const Bevel *bevel, const uint8_t *row, int column,
                               _Bool is_bevel) {
  int value;
  if (is_bevel) {
    int one = flat_sample16(bevel, bevel->one, column);
    if (one < 0 || one != flat_sample16(bevel, bevel->two, column)) {
      return 0;
    }
    value = 0;
  } else {
    value = flat_alpha16(row + column, bevel->alpha_width);
    if (value < 0) {
      return 0;
    }
  }
  return !palette_color(palette, value);
}

// ---- The loop nests

// An outer bevel or gradient glow
_Bool reflashed_shadow_outer_graded(const DropShadowFilter *filter, const uint8_t *alpha, uint32_t *output,
                                    int output_stride, int alpha_width, int alpha_height, int limit_x,
                                    int width, int height, const SRect *area, int x1, int y1, int x2, int y2,
                                    int clip_width, int clip_height, int here, int right, int below,
                                    int below_right, uint32_t color, uint32_t under) {
  Palette palette;
  palette_start(&palette, filter, color, under);
  Bevel bevel = {alpha, alpha_width, weights_of(here & 65535, right, below, below_right),
                 weights_of(below_right, below, right, here & 65535)};
  _Bool is_bevel = filter->is_bevel;
  const uint8_t *row = alpha;
  for (int line = 0; line < height; line++, output += output_stride) {
    if (is_bevel) {
      spans_of(&bevel, line, x1, y1, x2, y2, alpha_height, limit_x, width);
    }
    int y = area->top + line;
    // the columns whose colour goes over what is there
    int first = 0, end = 0;
    if (filter->is_composited && y > -1 && y < clip_height) {
      first = area->left < 0 ? -area->left : 0;
      end = clip_width - area->left < width ? clip_width - area->left : width;
    }
    int x = 0;
    for (; x + 4 <= width; x += 4) {
      v128_t colors = palette_colors(&palette, values4(&bevel, row, x, is_bevel));
      if (x >= first && x + 4 <= end) {
        colors = over4(colors, wasm_v128_load(output + x));
      } else if (x + 4 > first && x < end) {
        v128_t columns = wasm_i32x4_add(wasm_i32x4_splat(x), wasm_i32x4_const(0, 1, 2, 3));
        v128_t is_over = wasm_v128_and(wasm_i32x4_ge(columns, wasm_i32x4_splat(first)),
                                       wasm_i32x4_lt(columns, wasm_i32x4_splat(end)));
        v128_t there = wasm_v128_load(output + x);
        colors = wasm_v128_bitselect(over4(colors, there), colors, is_over);
      }
      wasm_v128_store(output + x, colors);
    }
    for (; x < width; x++) {
      uint32_t result = palette_color(&palette, value_of(&bevel, row, x, is_bevel));
      output[x] = x >= first && x < end ? over(result, output[x]) : result;
    }
    if (!is_bevel) {
      row += alpha_width;
    }
  }
  return 0;
}

// An outer shadow or glow
_Bool reflashed_shadow_outer(const DropShadowFilter *filter, const uint8_t *alpha, uint32_t *output,
                             int output_stride, int alpha_width, int width, int height, int here, int right,
                             int below, int below_right, uint32_t color) {
  Palette palette;
  palette_start(&palette, filter, color, 0);
  palette.is_gradient = 0;
  palette.mask = ~0u;
  palette.colors[255] = 0;  // no alpha
  palette.is_known[255] = 1;
  Weights weights = weights_of(here & 65535, right, below, below_right);
  v128_t byte = wasm_i32x4_splat(255);
  for (int line = 0; line < height; line++, alpha += alpha_width, output += output_stride) {
    int x = 0;
    for (; x + 4 <= width; x += 4) {
      v128_t values = blend_or_flat4(load_samples(alpha + x, alpha_width), weights);
      wasm_v128_store(output + x, palette_colors(&palette, wasm_v128_and(values, byte)));
    }
    for (; x < width; x++) {
      output[x] = palette_color(&palette, blend_or_flat(alpha + x, alpha_width, weights) & 255);
    }
  }
  return 0;
}

// An inner one's colour is cut to the source bitmap's alpha, where there is a bitmap
static inline void store_inner(uint32_t *output, const uint32_t *source, uint32_t color, _Bool is_cut) {
  *output = is_cut ? PreMultiplyColor(color, ~*source >> 24) : color;
}

// An inner bevel or gradient glow
_Bool reflashed_shadow_inner_graded(const DropShadowFilter *filter, const uint8_t *alpha, uint32_t *output,
                                    const uint32_t *source, int output_stride, int source_stride,
                                    int alpha_width, int alpha_height, int limit_x, int width, int height,
                                    const SRect *area, int x1, int y1, int x2, int y2, int clip_width,
                                    int clip_height, int here, int right, int below, int below_right,
                                    uint32_t color, uint32_t under) {
  Palette palette;
  palette_start(&palette, filter, color, under);
  Bevel bevel = {alpha, alpha_width, weights_of(here & 65535, right, below, below_right),
                 weights_of(below_right, below, right, here & 65535)};
  _Bool is_bevel = filter->is_bevel;
  const uint8_t *row = alpha;
  for (int line = 0; line < height; line++, output += output_stride, source += source_stride) {
    if (is_bevel) {
      spans_of(&bevel, line, x1, y1, x2, y2, alpha_height, limit_x, width);
    }
    int y = area->top + line;
    _Bool is_row_cut = !filter->is_composited && y >= 0 && y < clip_height;
    int x = 0, column = area->left;
    for (; x + 4 <= width; x += 4) {
      uint32_t colors[4];
      wasm_v128_store(colors, palette_colors(&palette, values4(&bevel, row, x, is_bevel)));
      for (int i = 0; i < 4; i++) {
        _Bool is_cut = is_row_cut && column + x + i >= 0 && column + x + i < clip_width;
        store_inner(output + x + i, source + x + i, colors[i], is_cut);
      }
    }
    for (; x < width; x++) {
      _Bool is_cut = is_row_cut && column + x >= 0 && column + x < clip_width;
      store_inner(output + x, source + x, palette_color(&palette, value_of(&bevel, row, x, is_bevel)),
                  is_cut);
    }
    if (!is_bevel) {
      row += alpha_width;
    }
  }
  return 0;
}

// An inner shadow or glow
_Bool reflashed_shadow_inner(const DropShadowFilter *filter, const uint8_t *alpha, uint32_t *output,
                             const uint32_t *source, int output_stride, int source_stride, int alpha_width,
                             int width, int height, const SRect *area, int clip_width, int clip_height,
                             int here, int right, int below, int below_right, uint32_t color) {
  Palette palette;
  palette_start(&palette, filter, color, 0);
  palette.is_gradient = 0;
  palette.mask = ~0u;
  palette.colors[255] = 0;
  palette.is_known[255] = 1;
  Weights weights = weights_of(here & 65535, right, below, below_right);
  for (int line = 0; line < height;
       line++, alpha += alpha_width, output += output_stride, source += source_stride) {
    int y = area->top + line;
    _Bool is_row_cut = y > -1 && y < clip_height;
    for (int x = 0; x < width; x++) {
      int column = area->left + x;
      _Bool is_cut = is_row_cut && column > -1 && column < clip_width;
      int value = blend_or_flat(alpha + x, alpha_width, weights) & 255;
      store_inner(output + x, source + x, palette_color(&palette, value), is_cut);
    }
  }
  return 0;
}

// A knockout's rows do not depend on each other, so helper threads can take some (platform/threads/helpers.h)
typedef struct {
  const DropShadowFilter *filter;
  const uint8_t *alpha;
  uint32_t *output;
  const uint32_t *source;
  int output_stride, source_stride, alpha_width, alpha_height, limit_x, width;
  const SRect *area;
  int x1, y1, x2, y2, source_width, source_height;
  Weights weights, first_weights;
  uint32_t color, under;
} Rows;

// Unless the source bitmap is the output, or part of it: a row could then read what another has written
static void knockout_in_bands(RowsWork *work, Rows *rows, int height) {
  if (height <= 0) {
    return;
  }
  intptr_t out = (intptr_t)rows->output, out_end = out + (height - 1) * rows->output_stride * 4;
  intptr_t from = (intptr_t)rows->source, from_end = from + (height - 1) * rows->source_stride * 4;
  intptr_t row = (rows->width > 0 ? rows->width : 0) * 4;
  _Bool is_apart = (out > out_end ? out : out_end) + row <= (from < from_end ? from : from_end) ||
                   (from > from_end ? from : from_end) + row <= (out < out_end ? out : out_end);
  if (is_apart) {
    in_bands(work, rows, height, 1, rows->width > 0 ? (uint64_t)rows->width * height : 0);
  } else {
    work(rows, 0, height);
  }
}

static void graded_knockout_rows(void *context, uint32_t first, uint32_t end) {
  const Rows *rows = context;
  Palette palette;
  palette_start(&palette, rows->filter, rows->color, rows->under);
  Bevel bevel = {rows->alpha, rows->alpha_width, rows->weights, rows->first_weights};
  _Bool is_bevel = rows->filter->is_bevel;
  int width = rows->width;
  _Bool is_narrow = fits_16_bits(rows->weights);
  const uint8_t *row = rows->alpha + (is_bevel ? 0 : (int)first * rows->alpha_width);
  uint32_t *output = rows->output + (int)first * rows->output_stride;
  const uint32_t *source = rows->source + (int)first * rows->source_stride;
  for (int line = first; line < (int)end;
       line++, output += rows->output_stride, source += rows->source_stride) {
    Knockout knockout = knockout_row(rows->filter, source, output, rows->area, line, rows->source_width,
                                     rows->source_height);
    if (!knockout.source) {
      __builtin_memset(output, 0, (width > 0 ? width : 0) * sizeof *output);
    } else {
      if (is_bevel) {
        spans_of(&bevel, line, rows->x1, rows->y1, rows->x2, rows->y2, rows->alpha_height, rows->limit_x,
                 width);
      }
      int x = 0;
      for (; x + 4 <= width; x += 4) {
        if (x % 16 == 0 && x + 16 <= width && is_blank16(&palette, &bevel, row, x, is_bevel) &&
            knock_out_nothing16(output, &knockout, x)) {
          x += 12;
          continue;
        }
        v128_t eight[2];
        if (is_narrow && x + 8 <= width && values8(&bevel, row, x, is_bevel, eight)) {
          store_knockout4(output, &knockout, x, palette_colors(&palette, eight[0]));
          store_knockout4(output, &knockout, x + 4, palette_colors(&palette, eight[1]));
          x += 4;
          continue;
        }
        v128_t colors = palette_colors(&palette, values4(&bevel, row, x, is_bevel));
        store_knockout4(output, &knockout, x, colors);
      }
      for (; x < width; x++) {
        store_knockout(output, &knockout, x, palette_color(&palette, value_of(&bevel, row, x, is_bevel)));
      }
    }
    if (!is_bevel) {
      row += rows->alpha_width;
    }
  }
}

// A knocked-out bevel or gradient glow
_Bool reflashed_shadow_knockout_graded(const DropShadowFilter *filter, const uint8_t *alpha, uint32_t *output,
                                       const uint32_t *source, int output_stride, int source_stride,
                                       int alpha_width, int alpha_height, int limit_x, int width, int height,
                                       const SRect *area, int x1, int y1, int x2, int y2, int source_width,
                                       int source_height, int here, int right, int below, int below_right,
                                       uint32_t color, uint32_t under) {
  Rows rows = {.filter = filter,
               .alpha = alpha,
               .output = output,
               .source = source,
               .output_stride = output_stride,
               .source_stride = source_stride,
               .alpha_width = alpha_width,
               .alpha_height = alpha_height,
               .limit_x = limit_x,
               .width = width,
               .area = area,
               .x1 = x1,
               .y1 = y1,
               .x2 = x2,
               .y2 = y2,
               .source_width = source_width,
               .source_height = source_height,
               .weights = weights_of(here & 65535, right, below, below_right),
               .first_weights = weights_of(below_right, below, right, here & 65535),
               .color = color,
               .under = under};
  knockout_in_bands(graded_knockout_rows, &rows, height);
  return 0;
}

static void knockout_rows(void *context, uint32_t first, uint32_t end) {
  const Rows *rows = context;
  Palette palette;
  palette_start(&palette, rows->filter, rows->color, 0);
  palette.is_gradient = 0;
  palette.mask = ~0u;
  palette.colors[255] = 0;
  palette.is_known[255] = 1;
  Weights weights = rows->weights;
  int width = rows->width, alpha_width = rows->alpha_width;
  _Bool is_narrow = fits_16_bits(weights);
  Bevel single = {.alpha_width = alpha_width, .weights = weights};
  const uint8_t *alpha = rows->alpha + (int)first * alpha_width;
  uint32_t *output = rows->output + (int)first * rows->output_stride;
  const uint32_t *source = rows->source + (int)first * rows->source_stride;
  for (int line = first; line < (int)end;
       line++, alpha += alpha_width, output += rows->output_stride, source += rows->source_stride) {
    Knockout knockout = knockout_row(rows->filter, source, output, rows->area, line, rows->source_width,
                                     rows->source_height);
    if (!knockout.source) {
      __builtin_memset(output, 0, (width > 0 ? width : 0) * sizeof *output);
      continue;
    }
    int x = 0;
    for (; x + 4 <= width; x += 4) {
      if (x % 16 == 0 && x + 16 <= width && is_blank16(&palette, &single, alpha, x, 0) &&
          knock_out_nothing16(output, &knockout, x)) {
        x += 12;
        continue;
      }
      v128_t eight[2];
      if (is_narrow && x + 8 <= width && values8(&single, alpha, x, 0, eight)) {
        store_knockout4(output, &knockout, x, palette_colors(&palette, eight[0]));
        store_knockout4(output, &knockout, x + 4, palette_colors(&palette, eight[1]));
        x += 4;
        continue;
      }
      v128_t values = blend_or_flat4(load_samples(alpha + x, alpha_width), weights);
      v128_t colors = palette_colors(&palette, wasm_v128_and(values, wasm_i32x4_splat(255)));
      store_knockout4(output, &knockout, x, colors);
    }
    for (; x < width; x++) {
      int value = blend_or_flat(alpha + x, alpha_width, weights) & 255;
      store_knockout(output, &knockout, x, palette_color(&palette, value));
    }
  }
}

// A knocked-out shadow or glow
_Bool reflashed_shadow_knockout(const DropShadowFilter *filter, const uint8_t *alpha, uint32_t *output,
                                const uint32_t *source, int output_stride, int source_stride, int alpha_width,
                                int width, int height, const SRect *area, int source_width, int source_height,
                                int here, int right, int below, int below_right, uint32_t color) {
  Rows rows = {.filter = filter,
               .alpha = alpha,
               .output = output,
               .source = source,
               .output_stride = output_stride,
               .source_stride = source_stride,
               .alpha_width = alpha_width,
               .width = width,
               .area = area,
               .source_width = source_width,
               .source_height = source_height,
               .weights = weights_of(here & 65535, right, below, below_right),
               .color = color};
  knockout_in_bands(knockout_rows, &rows, height);
  return 0;
}

// The rasteriser's blend modes and source-over on rows of premultiplied 16-bit pixels, two pixels at a time.
// Same results as AIR's own code (air_orig_*, NEON for some modes, plain C for the others), which still does
// pixels that aren't premultiplied and shader blends. tests/native/blend.spec.ts compares them for every
// mode. native/retarget/ir-patches.txt renames AIR's.
#include <stdint.h>
#include <wasm_simd128.h>

typedef struct {
  uint16_t blue, green, red, alpha;
} RGBI;

typedef enum {
  MULTIPLY = 3,
  SCREEN,
  LIGHTEN,
  DARKEN,
  DIFFERENCE,
  ADD,
  SUBTRACT,
  INVERT,
  ALPHA,
  ERASE,
  OVERLAY,
  HARD_LIGHT,
  SHADER,
} BlendMode;

void air_orig_BlendRGB(const RGBI *source, RGBI *output, int count, int mode, int is_solid, void *shader);

// ---- Arithmetic on eight channels, 1 being 255

#define CONSTANT(value) wasm_i16x8_const_splat(value)

static inline v128_t add(v128_t a, v128_t b) {
  return wasm_i16x8_add(a, b);
}

static inline v128_t subtract(v128_t a, v128_t b) {
  return wasm_i16x8_sub(a, b);
}

// Of channels up to 255: the product is in 65025ths, as sums of such products are
static inline v128_t multiply(v128_t a, v128_t b) {
  return wasm_i16x8_mul(a, b);
}

static inline v128_t twice(v128_t a) {
  return wasm_i16x8_shl(a, 1);
}

static inline v128_t rest_of(v128_t a) {
  return wasm_v128_xor(a, CONSTANT(255));
}

static inline v128_t divide_by_255(v128_t a) {
  return wasm_u16x8_shr(add(add(a, CONSTANT(1)), wasm_u16x8_shr(a, 8)), 8);
}

static inline v128_t at_most_255(v128_t a) {
  return wasm_i16x8_min(a, CONSTANT(255));
}

// ---- Two pixels, and each one's alpha in its four channels

typedef struct {
  v128_t color, alpha;
} Pixels;

static inline Pixels with_alphas(v128_t pixels) {
  return (Pixels){pixels, wasm_i16x8_shuffle(pixels, pixels, 3, 3, 3, 3, 7, 7, 7, 7)};
}

// Not a bitselect: Firefox 100 to 128 at least (right in 140) swaps its two sides when the mask is a constant
// of whole lanes
static inline v128_t replace_alpha(v128_t color, v128_t alpha) {
  return wasm_i16x8_shuffle(color, alpha, 0, 1, 2, 11, 4, 5, 6, 15);
}

// Not 0 where 0 <= colour <= alpha <= 255 doesn't hold in both. With it, nothing below leaves 16 bits
static inline v128_t find_malformed(Pixels a, Pixels b) {
  v128_t is_above_alpha = wasm_v128_or(wasm_u16x8_sub_sat(a.color, a.alpha),
                                       wasm_u16x8_sub_sat(b.color, b.alpha));
  v128_t is_above_255 = wasm_v128_andnot(wasm_v128_or(a.alpha, b.alpha), CONSTANT(255));
  return wasm_v128_or(is_above_alpha, is_above_255);
}

// ---- The modes, on premultiplied colours

// top + (1 - top's alpha) * bottom
static inline v128_t put_over(v128_t top, v128_t rest_of_top, v128_t bottom) {
  return add(top, divide_by_255(multiply(rest_of_top, bottom)));
}

// Overlay and hard light: `decides` is the one whose brightness chooses between multiplying and screening
static inline v128_t light(Pixels source, Pixels below, Pixels decides) {
  v128_t dark = divide_by_255(add(multiply(add(rest_of(below.alpha), twice(below.color)), source.color),
                                  multiply(rest_of(source.alpha), below.color)));
  v128_t product = add(multiply(subtract(twice(source.color), source.alpha), below.color),
                       multiply(subtract(source.alpha, source.color), below.alpha));
  v128_t quotient = wasm_u16x8_shr(add(product, wasm_u16x8_shr(add(product, CONSTANT(255)), 8)), 8);
  v128_t bright = subtract(subtract(add(source.color, below.color), quotient), CONSTANT(1));
  v128_t is_bright = wasm_i16x8_lt(wasm_u16x8_shr(decides.alpha, 1), decides.color);
  return wasm_v128_bitselect(bright, dark, is_bright);
}

#define ALWAYS_INLINE __attribute__((always_inline)) inline

static ALWAYS_INLINE v128_t blend(BlendMode mode, Pixels source, Pixels below) {
  v128_t s = source.color, b = below.color;
  v128_t rest_of_source = rest_of(source.alpha), rest_of_below = rest_of(below.alpha);
  v128_t color;
  switch (mode) {
  // the formulas of some give the right alpha by themselves
  case MULTIPLY: return divide_by_255(add(multiply(rest_of_source, b), multiply(add(rest_of_below, b), s)));
  case SCREEN: return divide_by_255(subtract(multiply(add(s, b), CONSTANT(255)), multiply(s, b)));
  case LIGHTEN: return wasm_u16x8_max(put_over(s, rest_of_source, b), put_over(b, rest_of_below, s));
  case DARKEN: return wasm_u16x8_min(put_over(s, rest_of_source, b), put_over(b, rest_of_below, s));
  case ADD: return at_most_255(add(s, b));
  case SUBTRACT: return replace_alpha(wasm_u16x8_sub_sat(b, s), at_most_255(add(source.alpha, below.alpha)));
  case ALPHA: return divide_by_255(multiply(b, source.alpha));
  case ERASE: return divide_by_255(multiply(b, rest_of_source));

  case DIFFERENCE: {
    v128_t common = wasm_u16x8_min(multiply(s, below.alpha), multiply(b, source.alpha));
    color = divide_by_255(subtract(multiply(add(s, b), CONSTANT(255)), twice(common)));
    break;
  }
  case INVERT: {
    v128_t covered = multiply(source.alpha, b);
    color = divide_by_255(subtract(multiply(add(b, source.alpha), CONSTANT(255)), twice(covered)));
    break;
  }
  case OVERLAY: color = light(source, below, below); break;
  case HARD_LIGHT: color = light(source, below, source); break;
  default: __builtin_unreachable();
  }
  return replace_alpha(color, put_over(source.alpha, rest_of_source, below.alpha));
}

// ---- Rows. A solid source is one pixel for all

static ALWAYS_INLINE void blend_row(BlendMode mode, const RGBI *source, RGBI *output, int count,
                                    _Bool is_solid) {
  const int step = is_solid ? 0 : 1;
  Pixels from = with_alphas(wasm_v128_load64_splat(source));
  for (; count >= 4; count -= 4, output += 4, source += 4 * step) {
    Pixels from_2 = from;
    if (!is_solid) {
      from = with_alphas(wasm_v128_load(source));
      from_2 = with_alphas(wasm_v128_load(source + 2));
    }
    Pixels below = with_alphas(wasm_v128_load(output)), below_2 = with_alphas(wasm_v128_load(output + 2));
    v128_t malformed = wasm_v128_or(find_malformed(from, below), find_malformed(from_2, below_2));
    if (__builtin_expect(wasm_v128_any_true(malformed), 0)) {
      break;
    }
    wasm_v128_store(output, blend(mode, from, below));
    wasm_v128_store(output + 2, blend(mode, from_2, below_2));
  }
  for (; count >= 2; count -= 2, output += 2, source += 2 * step) {
    if (!is_solid) {
      from = with_alphas(wasm_v128_load(source));
    }
    Pixels below = with_alphas(wasm_v128_load(output));
    if (__builtin_expect(wasm_v128_any_true(find_malformed(from, below)), 0)) {
      air_orig_BlendRGB(source, output, 1, mode, 0, 0);
      air_orig_BlendRGB(source + step, output + 1, 1, mode, 0, 0);
    } else {
      wasm_v128_store(output, blend(mode, from, below));
    }
  }
  if (count) {
    from = with_alphas(wasm_v128_load64_zero(source));
    Pixels below = with_alphas(wasm_v128_load64_zero(output));
    if (wasm_v128_any_true(find_malformed(from, below))) {
      air_orig_BlendRGB(source, output, 1, mode, 0, 0);
    } else {
      wasm_v128_store64_lane(output, blend(mode, from, below), 0);
    }
  }
}

// It keeps the low byte, so malformed pixels need no other code
static inline v128_t composite(Pixels source, v128_t below) {
  v128_t shown = wasm_u16x8_shr(multiply(below, subtract(CONSTANT(256), source.alpha)), 8);
  return wasm_v128_and(add(source.color, shown), CONSTANT(255));
}

static ALWAYS_INLINE void composite_row(const RGBI *source, RGBI *output, int count, _Bool is_solid) {
  for (; count >= 2; count -= 2, output += 2) {
    Pixels from = with_alphas(is_solid ? wasm_v128_load64_splat(source) : wasm_v128_load(source));
    wasm_v128_store(output, composite(from, wasm_v128_load(output)));
    source += is_solid ? 0 : 2;
  }
  if (count > 0) {
    Pixels from = with_alphas(wasm_v128_load64_zero(source));
    wasm_v128_store64_lane(output, composite(from, wasm_v128_load64_zero(output)), 0);
  }
}

// ---- What the rasteriser calls

void reflashed_composite_rgb(const RGBI *source, RGBI *output, int count) {
  composite_row(source, output, count, 0);
}

void reflashed_composite_solid(const RGBI *source, RGBI *output, int count) {
  composite_row(source, output, count, 1);
}

void reflashed_blend_rgb(const RGBI *source, RGBI *output, int count, int mode, int is_solid, void *shader) {
  if (count < 1) {
    return;
  }
  // a loop of its own for each
#define ROW_OF(mode) \
  case mode: blend_row(mode, source, output, count, is_solid); return;
  switch (mode) {
    ROW_OF(MULTIPLY)
    ROW_OF(SCREEN)
    ROW_OF(LIGHTEN)
    ROW_OF(DARKEN)
    ROW_OF(DIFFERENCE)
    ROW_OF(ADD)
    ROW_OF(SUBTRACT)
    ROW_OF(INVERT)
    ROW_OF(ALPHA)
    ROW_OF(ERASE)
    ROW_OF(OVERLAY)
    ROW_OF(HARD_LIGHT)
  case SHADER:
    if (shader) {
      air_orig_BlendRGB(source, output, count, mode, is_solid, shader);
      return;
    }
  }
  composite_row(source, output, count, is_solid);
}

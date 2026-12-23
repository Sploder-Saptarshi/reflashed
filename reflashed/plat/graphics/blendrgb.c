/* The rasteriser's blend modes and source-over on rows of premultiplied 16-bit pixels (B G R A), two pixels
 * at a time. Same results as AIR's own code (air_orig_*, NEON for some modes, plain C for the others), which
 * still does pixels that aren't premultiplied and shader blends. tests/native/blend.spec.ts compares them for
 * every mode. reflashed/retarget/ir-patches.txt renames AIR's. */
#include <wasm_simd128.h>
#include <stdint.h>

typedef struct {
  uint16_t b, g, r, a;
} RGBI;

void air_orig_BlendRGB(const RGBI *s, RGBI *d, int n, int mode, int solid, void *shader);

#define K(v) wasm_i16x8_const_splat(v)
#define ALPHAS(v) wasm_i16x8_shuffle(v, v, 3, 3, 3, 3, 7, 7, 7, 7)
#define MUL wasm_i16x8_mul
#define ADD wasm_i16x8_add
#define SUB wasm_i16x8_sub
#define SRCOVER(s, sa, d) wasm_v128_and(ADD(s, wasm_u16x8_shr(MUL(d, SUB(K(256), sa)), 8)), K(255))
#define DIV(t) div255(t)

static inline v128_t div255(v128_t t) {
  return wasm_u16x8_shr(ADD(ADD(t, K(1)), wasm_u16x8_shr(t, 8)), 8);
}

/* 0 <= colour <= alpha <= 255 in both, so that nothing below leaves 16 bits */
static inline v128_t wrong(v128_t s, v128_t sa, v128_t d, v128_t da) {
  return wasm_v128_or(wasm_v128_or(wasm_u16x8_sub_sat(s, sa), wasm_u16x8_sub_sat(d, da)),
                      wasm_v128_andnot(wasm_v128_or(sa, da), K(255)));
}

static inline int proper(v128_t s, v128_t sa, v128_t d, v128_t da) {
  return !wasm_v128_any_true(wrong(s, sa, d, da));
}

/* not a bitselect: Firefox 100 to 128 at least (right in 140) swaps its two sides when the mask is a constant
 * of whole lanes (docs/NOTES.md, Session 98) */
static inline v128_t withAlpha(v128_t c, v128_t a) {
  return wasm_i16x8_shuffle(c, a, 0, 1, 2, 11, 4, 5, 6, 15);
}

static inline v128_t over(v128_t x, v128_t ix, v128_t y) {
  return ADD(x, DIV(MUL(ix, y)));
} /* x + (1 - xa) y */

/* overlay / hard light: c is the pixel that decides, m its alpha */
static inline v128_t light(v128_t s, v128_t sa, v128_t d, v128_t da, v128_t isa, v128_t ida, v128_t c,
                           v128_t ca) {
  v128_t dark = DIV(ADD(MUL(ADD(ida, wasm_i16x8_shl(d, 1)), s), MUL(isa, d)));
  v128_t t = ADD(MUL(SUB(wasm_i16x8_shl(s, 1), sa), d), MUL(SUB(sa, s), da));
  v128_t lit = SUB(SUB(ADD(s, d), wasm_u16x8_shr(ADD(t, wasm_u16x8_shr(ADD(t, K(255)), 8)), 8)), K(1));
  return wasm_v128_bitselect(lit, dark, wasm_i16x8_lt(wasm_u16x8_shr(ca, 1), c));
}

static __attribute__((always_inline)) inline v128_t blend(int mode, v128_t s, v128_t sa, v128_t d,
                                                          v128_t da) {
  v128_t isa = wasm_v128_xor(sa, K(255)), ida = wasm_v128_xor(da, K(255)), c;
  switch (mode) {
  /* the formulas of 3 to 6 give the right alpha by themselves */
  case 3: return DIV(ADD(MUL(isa, d), MUL(ADD(ida, d), s)));
  case 4: return DIV(SUB(MUL(ADD(s, d), K(255)), MUL(s, d)));
  case 5: return wasm_u16x8_max(over(s, isa, d), over(d, ida, s));
  case 6: return wasm_u16x8_min(over(s, isa, d), over(d, ida, s));
  case 7:
    c = DIV(SUB(MUL(ADD(s, d), K(255)), wasm_i16x8_shl(wasm_u16x8_min(MUL(s, da), MUL(d, sa)), 1)));
    break;
  case 8: return wasm_i16x8_min(ADD(s, d), K(255));
  case 9: return withAlpha(wasm_u16x8_sub_sat(d, s), wasm_i16x8_min(ADD(sa, da), K(255)));
  case 10: c = DIV(SUB(MUL(ADD(d, sa), K(255)), wasm_i16x8_shl(MUL(sa, d), 1))); break;
  case 11: return DIV(MUL(d, sa));
  case 12: return DIV(MUL(d, isa));
  case 13: c = light(s, sa, d, da, isa, ida, d, da); break;
  case 14: c = light(s, sa, d, da, isa, ida, s, sa); break;
  default: __builtin_unreachable();
  }
  return withAlpha(c, over(sa, isa, da));
}

static __attribute__((always_inline)) inline void row(int mode, const RGBI *s, RGBI *d, int n, int solid) {
  v128_t vs = wasm_v128_load64_splat(s), sa = ALPHAS(vs);
  for (; n >= 4; n -= 4, d += 4) {
    v128_t d0 = wasm_v128_load(d), d1 = wasm_v128_load(d + 2), a0 = ALPHAS(d0), a1 = ALPHAS(d1), v1 = vs,
           sa1 = sa;
    if (!solid) {
      vs = wasm_v128_load(s);
      sa = ALPHAS(vs);
      v1 = wasm_v128_load(s + 2);
      sa1 = ALPHAS(v1);
    }
    if (__builtin_expect(wasm_v128_any_true(wasm_v128_or(wrong(vs, sa, d0, a0), wrong(v1, sa1, d1, a1))),
                         0)) {
      break;
    }
    wasm_v128_store(d, blend(mode, vs, sa, d0, a0));
    wasm_v128_store(d + 2, blend(mode, v1, sa1, d1, a1));
    if (!solid) {
      s += 4;
    }
  }
  for (; n >= 2; n -= 2, d += 2) {
    v128_t vd = wasm_v128_load(d), da = ALPHAS(vd);
    if (!solid) {
      vs = wasm_v128_load(s);
      sa = ALPHAS(vs);
    }
    if (__builtin_expect(proper(vs, sa, vd, da), 1)) {
      wasm_v128_store(d, blend(mode, vs, sa, vd, da));
    } else {
      air_orig_BlendRGB(s, d, 1, mode, 0, 0);
      air_orig_BlendRGB(solid ? s : s + 1, d + 1, 1, mode, 0, 0);
    }
    if (!solid) {
      s += 2;
    }
  }
  if (n) {
    v128_t vd = wasm_v128_load64_zero(d), da = ALPHAS(vd);
    vs = wasm_v128_load64_zero(s);
    sa = ALPHAS(vs);
    if (proper(vs, sa, vd, da)) {
      wasm_v128_store64_lane(d, blend(mode, vs, sa, vd, da), 0);
    } else {
      air_orig_BlendRGB(s, d, 1, mode, 0, 0);
    }
  }
}

/* source-over keeps the low byte, so malformed pixels need no other code */
static __attribute__((always_inline)) inline void over_row(const RGBI *s, RGBI *d, int n, int step) {
  for (; n >= 2; n -= 2, d += 2, s += 2 * step) {
    v128_t v = step ? wasm_v128_load(s) : wasm_v128_load64_splat(s);
    wasm_v128_store(d, SRCOVER(v, ALPHAS(v), wasm_v128_load(d)));
  }
  if (n > 0) {
    v128_t v = wasm_v128_load64_zero(s);
    wasm_v128_store64_lane(d, SRCOVER(v, ALPHAS(v), wasm_v128_load64_zero(d)), 0);
  }
}

void reflashed_composite_rgb(const RGBI *s, RGBI *d, int n) {
  over_row(s, d, n, 1);
}

void reflashed_composite_solid(const RGBI *s, RGBI *d, int n) {
  over_row(s, d, n, 0);
}

void reflashed_blend_rgb(const RGBI *s, RGBI *d, int n, int mode, int solid, void *shader) {
  if (n < 1) {
    return;
  }
  switch (mode) {
#define M(k) \
  case k: row(k, s, d, n, solid); return;
  M(3) M(4) M(5) M(6) M(7) M(8) M(9) M(10) M(11) M(12) M(13) M(14) case 15:
    if (shader) {
      air_orig_BlendRGB(s, d, n, mode, solid, shader);
      return;
    }
  }
  over_row(s, d, n, !solid);
}

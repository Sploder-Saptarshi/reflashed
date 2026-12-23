/* CRaster::Blt32to32BA and Blt32toIBA: a row of a smoothed 32 bit bitmap, sampled like the Windows Flash
 * Player's SIMD code, which has four ways of doing it (read from its code, checked with
 * tests/adobe/src/bitmaps): LEVEL    dy 0 and all of the row between two columns: down first, then sideways,
 * 8 bit fractions, each step rounded down; SLANTED  the other way round, for Blt32to32BA; WEIGHTS  one weight
 * a corner from 7 bit fractions, all of the row: slanted in Blt32toIBA, short rows in both; CORNERS  one
 * weight a corner from 8 bit fractions, as AIR for iOS does all of it: what LEVEL's and SLANTED's groups of
 *            four leave over, and bitmaps one pixel wide or high. */
#include <wasm_simd128.h>
#include <stdint.h>

typedef struct {
  int32_t x, y;
} point;

typedef struct {
  uint8_t *color;
  uint8_t *bitmap;
  int32_t dx, dy, f16, sx, sy;
} blt; /* RColor {transparent 44, kind 46, style 80}, SBitmapCore {width 40, height 48, row bytes 56} */

void *_ZN11SBitmapCore13GetBMBaseAddrEv(void *b);
void air_orig_Blt32toIBA(const blt *b, point *p, int n, uint64_t *out);

/* a + ((b - a) * f >> 8) is (a * 256 + (b - a) * f) >> 8, which fits 16 unsigned bits */
static inline v128_t mix(v128_t a, v128_t b, int f) {
  return wasm_u16x8_shr(
      wasm_i16x8_add(wasm_i16x8_shl(a, 8), wasm_i16x8_mul(wasm_i16x8_sub(b, a), wasm_i16x8_splat(f))), 8);
}

static inline v128_t mulhi(v128_t a, v128_t b) {
  return wasm_i16x8_shuffle(wasm_u32x4_extmul_low_u16x8(a, b), wasm_u32x4_extmul_high_u16x8(a, b), 1, 3, 5, 7,
                            9, 11, 13, 15);
}

enum { LEVEL, SLANTED, WEIGHTS, CORNERS };

/* wide: 16 bits a channel (RGBI) instead of 8 */
static inline __attribute__((always_inline)) void row(const blt *b, point *p, int n, void *out, _Bool wide,
                                                      uint32_t opaque) {
  const int w = *(int *)(b->bitmap + 40), h = *(int *)(b->bitmap + 48), rb = *(int *)(b->bitmap + 56),
            dx = b->dx, dy = b->dy, fast = n & ~3;
  const uint8_t *base = _ZN11SBitmapCore13GetBMBaseAddrEv(b->bitmap);
  int x = p->x, y = p->y, last = (x + (fast - 1) * dx) >> 16, how;
  if (w < 2 || h < 2 || rb >= 0x8000 || rb <= -0x8000) {
    how = CORNERS;
  } else if (n >= 4 && dy == 0 && x >= 0 && x >> 16 <= w - 2 && last >= 0 && last <= w - 2) {
    how = LEVEL;
  } else {
    how = n >= 4 && !wide ? SLANTED : WEIGHTS;
  }
  for (int i = 0; i < n; i++, x += dx, y += dy) {
    int l = x >> 16, t = y >> 16, fx = x >> 8 & 255, fy = y >> 8 & 255;
    const uint32_t *a = (const uint32_t *)(base + t * rb) + l,
                   *c = (const uint32_t *)((const uint8_t *)a + (t == h - 1 ? rb - rb * h : rb));
    v128_t top, low, m; /* [left, right] of the two rows */
    if (l != w - 1) {
      top = wasm_u16x8_load8x8(a);
      low = wasm_u16x8_load8x8(c);
    } else {
      top = wasm_u16x8_extend_low_u8x16(wasm_u32x4_make(a[0], a[1 - w], 0, 0));
      low = wasm_u16x8_extend_low_u8x16(wasm_u32x4_make(c[0], c[1 - w], 0, 0));
    } /* the edges repeat */
    if (i >= fast && how < WEIGHTS) {
      how = CORNERS;
    }
    if (how == LEVEL) {
      m = mix(top, low, fy);
      m = mix(m, wasm_i64x2_shuffle(m, m, 1, 1), fx);
    } else if (how == SLANTED) {
      m = mix(mix(top, wasm_i64x2_shuffle(top, top, 1, 1), fx),
              mix(low, wasm_i64x2_shuffle(low, low, 1, 1), fx), fy);
    } else if (how == WEIGHTS) {
      fx >>= 1;
      fy >>= 1;
      v128_t k = wasm_i64x2_shuffle(wasm_i16x8_splat(128 - fx), wasm_i16x8_splat(fx), 0, 2),
             r = wasm_i16x8_const_splat(257);
      v128_t u = mulhi(wasm_i16x8_mul(top, r), wasm_i16x8_mul(k, wasm_i16x8_splat(128 - fy)));
      v128_t v = mulhi(wasm_i16x8_mul(low, r), wasm_i16x8_mul(k, wasm_i16x8_splat(fy)));
      m = wasm_i16x8_add(u, v);
      m = wasm_u16x8_shr(wasm_i16x8_add(m, wasm_i64x2_shuffle(m, m, 1, 1)), 6);
    } else {
      int q = (256 - fx) * (256 - fy) >> 8, r = fx * (256 - fy) >> 8, s = (256 - fx) * fy >> 8;
      v128_t u = wasm_i16x8_mul(top, wasm_i64x2_shuffle(wasm_i16x8_splat(q), wasm_i16x8_splat(r), 0, 2));
      v128_t v = wasm_i16x8_mul(
          low, wasm_i64x2_shuffle(wasm_i16x8_splat(s), wasm_i16x8_splat(256 - q - r - s), 0, 2));
      m = wasm_i16x8_add(u, v);
      m = wasm_u16x8_shr(wasm_i16x8_add(m, wasm_i64x2_shuffle(m, m, 1, 1)), 8);
    }
    if (wide) {
      ((uint64_t *)out)[i] = wasm_i64x2_extract_lane(m, 0);
    } else {
      ((uint32_t *)out)[i] = wasm_i32x4_extract_lane(wasm_u8x16_narrow_i16x8(m, m), 0) | opaque;
    }
  }
  p->x = x;
  p->y = y;
}

void _ZN7CRaster11Blt32to32BAERK7BltInfoR6SPOINTiPj(const blt *b, point *p, int n, uint32_t *out) {
  row(b, p, n, out, 0, b->color[44] ? 0 : 0xff000000u);
}

void _ZN7CRaster10Blt32toIBAERK7BltInfoR6SPOINTiP4RGBI(const blt *b, point *p, int n, uint64_t *out) {
  int sx = b->sx < 0 ? -b->sx : b->sx, sy = b->sy < 0 ? -b->sy : b->sy, dx = b->dx < 0 ? -b->dx : b->dx,
      dy = b->dy < 0 ? -b->dy : b->dy;
  if ((*(uint8_t **)(b->color + 80))[2] & 4 && (sx > 65536 || sy > 65536 || dx > 65536 || dy > 65536)) {
    air_orig_Blt32toIBA(b, p, n, out);
    return;
  } /* averaged while shrinking */
  row(b, p, n, out, 1, 0);
}

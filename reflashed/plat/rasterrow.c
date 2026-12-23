/* The rasteriser's row copies, eight or four pixels at a time: 32-bit BGRA surface <-> the 16-bit-per-channel
 * rows it composites in. AIR's own (air_orig_*) take one pixel at a time on this build; same results.
 * tests/native/blend.spec.ts compares them. tools/air/irpatch.txt renames AIR's. */
#include <wasm_simd128.h>
#include <stdint.h>

typedef struct {
  uint16_t b, g, r, a;
} RGBI;

#define I32(p, o) (*(int32_t *)((char *)(p) + (o)))

/* CRaster: 60 surface, 225 surface has alpha (and 240 says how), 228 its end: base, 236 rows, 244 bytes a
 * row; 248 x of the clip */

void _ZN7CRaster13DrawRGBSlab32EPS_iiPK4RGBIb(char *c, int x0, int x1, const RGBI *s, int opaque) {
  if (!c || !I32(c, 60)) {
    return;
  }
  uint32_t *d = (uint32_t *)I32(c, 60) + I32(c, 248) + x0;
  int n = x1 - x0;
  v128_t low = wasm_i16x8_const_splat(255),
         solid = opaque ? wasm_i32x4_const_splat(0xff000000) : wasm_i32x4_const_splat(0);
  for (; n >= 4; n -= 4, d += 4, s += 4) {
    wasm_v128_store(d,
                    wasm_v128_or(solid, wasm_u8x16_narrow_i16x8(wasm_v128_and(wasm_v128_load(s), low),
                                                                wasm_v128_and(wasm_v128_load(s + 2), low))));
  }
  for (; n > 0; n--, d++, s++) {
    v128_t v = wasm_v128_and(wasm_v128_load64_zero(s), low);
    wasm_v128_store32_lane(d, wasm_v128_or(solid, wasm_u8x16_narrow_i16x8(v, v)), 0);
  }
}

static inline void widen(const uint32_t *s, RGBI *d, int n, v128_t set) {
  for (; n >= 4; n -= 4, s += 4, d += 4) {
    v128_t v = wasm_v128_load(s);
    wasm_v128_store(d, wasm_v128_or(set, wasm_u16x8_extend_low_u8x16(v)));
    wasm_v128_store(d + 2, wasm_v128_or(set, wasm_u16x8_extend_high_u8x16(v)));
  }
  for (; n > 0; n--, s++, d++) {
    wasm_v128_store64_lane(d, wasm_v128_or(set, wasm_u16x8_extend_low_u8x16(wasm_v128_load32_zero(s))), 0);
  }
}

void _ZN7CRaster15GetBackground32EPS_iiP4RGBI(char *c, int x0, int x1, RGBI *d) {
  const uint32_t *s = (const uint32_t *)I32(c, 60) + I32(c, 248) + x0,
                 *end = (const uint32_t *)((char *)I32(c, 228) + I32(c, 236) * I32(c, 244));
  int n = x1 - x0;
  if (s >= end) {
    return;
  }
  if (n < 0 || n > end - s) {
    n = end - s;
  }
  widen(s, d, n,
        *(uint8_t *)(c + 225) && I32(c, 240) != 2 ? wasm_i16x8_const(0, 0, 0, 255, 0, 0, 0, 255)
                                                  : wasm_i16x8_const_splat(0));
}

/* a row of a 32-bit bitmap: here only where it is copied pixel for pixel, the rest (scaled, rotated) stays
 * AIR's */
char *_ZN11SBitmapCore13GetBMBaseAddrEv(void *);
void air_orig_Blt32toI(int *b, int *p, int n, RGBI *d);

void _ZN7CRaster8Blt32toIERK7BltInfoR6SPOINTiP4RGBI(int *b, int *p, int n, RGBI *d) {
  if (n < 1) {
    return;
  }
  int x = p[0] >> 16, end = p[0] + b[2] * n;
  if (b[3] || end >> 16 != x + n) {
    air_orig_Blt32toI(b, p, n, d);
    return;
  }
  const uint32_t *s =
      (const uint32_t *)(_ZN11SBitmapCore13GetBMBaseAddrEv((void *)b[1]) + (p[1] >> 16) * I32(b[1], 56)) + x;
  p[0] = end;
  widen(s, d, n, wasm_i16x8_const_splat(0));
}

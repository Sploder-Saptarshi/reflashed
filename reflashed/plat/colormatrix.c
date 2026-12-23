/* ColorMatrixFilter with a matrix whose rows stay in 16 bits (GenerateOptimizedMatrix sets `fixed`): nearly
 * every one. AIR's ARM code works in 32 bits a pixel at a time; Flash Player on Intel works in SSE's 16 bits,
 * two pixels at a time, and rounds differently. Translucent pixels show it: gray of a pixel with alpha 13 is
 * C9 there and D7 on ARM. This is the Intel way, read from Flash Player 35's x86_64 code; the rounding (+ 2)
 * is from Windows, checked against the Windows projector (tests/adobe/src/colormatrix). tools/air/irpatch.txt
 * renames AIR's function.
 *
 * out = (sum of (c * 128 * k) >> 16, k = matrix * 2048, + 2) >> 2, in 16 bits; coefficients out of range or
 * NaN are 0. The premultiplied source is divided by its alpha with one bit less than UnMultiplyColor keeps,
 * except in the last width % 4 pixels of a row, which use UnMultiplyColor. */
#include <wasm_simd128.h>
#include <stdint.h>

typedef struct {
  int l, r, t, b;
} SRECT;

typedef struct {
  void *vt;
  int f4;
  int height[2], width[2], type[2];
} Canvas; /* 1: opaque or plain alpha, 2: premultiplied */

typedef struct {
  char base[40];
  float m[20];
  _Bool fixed, alphaOnly, f122;
  int k[20];
} ColorMatrixFilter;

_Static_assert(__builtin_offsetof(ColorMatrixFilter, k) == 124, "ColorMatrixFilter");
extern const uint32_t unmultiplyTable[256];
_Bool air_orig_ColorMatrixThread(const ColorMatrixFilter *, Canvas *, const SRECT *, Canvas *, const SRECT *,
                                 double *, const SRECT *, double *, SRECT *);
_Bool _Z22ClipSourceAndDestRectsiiP6CanvasP5SRECTS2_(int, int, Canvas *, SRECT *, SRECT *);
char *_Z15CalcStartOffsetP6CanvasRK5SRECTPi(Canvas *, const SRECT *, int *);
uint32_t _Z16PreMultiplyColorjj(uint32_t, uint32_t), _Z15UnMultiplyColorj(uint32_t);
long lrint(double);

static inline v128_t mulhi(v128_t a, v128_t b) {
  return wasm_i16x8_shuffle(wasm_i32x4_extmul_low_i16x8(a, b), wasm_i32x4_extmul_high_i16x8(a, b), 1, 3, 5, 7,
                            9, 11, 13, 15);
}

#define ALPHA wasm_i16x8_const(0, 0, 0, 255, 0, 0, 0, 255)

/* two pixels, 16 bits a channel (B G R A) */
static inline v128_t two(v128_t c, const v128_t k[5], int premulSrc, int premulDst) {
  v128_t s;
  if (premulSrc && !wasm_i16x8_all_true(wasm_v128_or(wasm_i16x8_eq(c, ALPHA),
                                                     wasm_i16x8_const(-1, -1, -1, 0, -1, -1, -1, 0)))) {
    uint32_t a = unmultiplyTable[wasm_u16x8_extract_lane(c, 3)] | 0x1000000,
             b = unmultiplyTable[wasm_u16x8_extract_lane(c, 7)] | 0x1000000;
    v128_t t = wasm_i16x8_make(a, a, a, a >> 16, b, b, b, b >> 16);
    s = wasm_u16x8_shr(wasm_i16x8_add(wasm_i16x8_mul(c, t), wasm_i16x8_const_splat(127)), 1);
  } else {
    s = wasm_i16x8_shl(c, 7);
  }
  v128_t o = wasm_i16x8_add(k[4], mulhi(wasm_i16x8_shuffle(s, s, 2, 2, 2, 2, 6, 6, 6, 6), k[0]));
  o = wasm_i16x8_add(o, mulhi(wasm_i16x8_shuffle(s, s, 1, 1, 1, 1, 5, 5, 5, 5), k[1]));
  o = wasm_i16x8_add(o, mulhi(wasm_i16x8_shuffle(s, s, 0, 0, 0, 0, 4, 4, 4, 4), k[2]));
  o = wasm_i16x8_add(o, mulhi(wasm_i16x8_shuffle(s, s, 3, 3, 3, 3, 7, 7, 7, 7), k[3]));
  o = wasm_i16x8_min(wasm_i16x8_max(wasm_i16x8_shr(o, 2), wasm_i16x8_const_splat(0)),
                     wasm_i16x8_const_splat(255));
  v128_t x = wasm_v128_or(o, ALPHA);
  if (!premulDst) {
    return x;
  }
  v128_t p = wasm_i16x8_mul(x, wasm_i16x8_shuffle(o, o, 3, 3, 3, 3, 7, 7, 7, 7));
  return wasm_u16x8_shr(wasm_i16x8_add(wasm_i16x8_add(p, wasm_u16x8_shr(p, 8)), wasm_i16x8_const_splat(1)),
                        8);
}

static inline v128_t pair(v128_t c, const v128_t k[5], v128_t zero, int premulSrc, int premulDst) {
  return wasm_v128_any_true(c) ? two(c, k, premulSrc, premulDst) : zero;
}

static uint32_t clamp(float f) {
  int i = (int)lrint(f);
  return i > 255 ? 255 : i < 0 ? 0 : (uint32_t)i;
}

_Bool _ZN17ColorMatrixFilter19PerformFilterThreadEP6CanvasRK5SRECTS1_S4_S4_PdS1_PS3_(
    const ColorMatrixFilter *f, Canvas *src, const SRECT *srcRect, Canvas *dst, const SRECT *dstRect,
    double *a5, const SRECT *a6, double *a7, SRECT *a8) {
  if (!src || !dst || f->alphaOnly || !f->fixed) {
    return air_orig_ColorMatrixThread(f, src, srcRect, dst, dstRect, a5, a6, a7, a8);
  }
  SRECT sr = *srcRect, dr = *dstRect;
  if (!_Z22ClipSourceAndDestRectsiiP6CanvasP5SRECTS2_(src->width[0], src->height[0], dst, &sr, &dr)) {
    return 1;
  }
  int ps = src->type[0] == 2, pd = dst->type[0] == 2;
  if ((unsigned)src->type[0] - 1 > 1 || (unsigned)dst->type[0] - 1 > 1) {
    return 0;
  }
  uint32_t fill = ((clamp(f->m[4]) + clamp(f->m[9])) << 16) + clamp(f->m[14]) +
                  0xff000000u; /* red + green: Adobe's slip */
  if (pd) {
    fill = _Z16PreMultiplyColorjj(fill, clamp(f->m[19]));
  }
  typedef _Bool (*Lock)(Canvas *);
  if (!((Lock *)dst->vt)[5](dst) || !((Lock *)src->vt)[5](src)) {
    return 1;
  }
  int w = dr.r - dr.l, h = dr.b - dr.t, ss, ds;
  const uint32_t *s = (const uint32_t *)_Z15CalcStartOffsetP6CanvasRK5SRECTPi(src, &sr, &ss);
  uint32_t *d = (uint32_t *)_Z15CalcStartOffsetP6CanvasRK5SRECTPi(dst, &dr, &ds);
  if (!s || !d) {
    return 0;
  }
  ss >>= 2;
  ds >>= 2;
  v128_t k[5];
  for (int i = 0; i < 5; i++) { /* column i: what red, green, blue, alpha, 1 add to B G R A */
    short r = (short)f->k[i], g = (short)f->k[5 + i], b = (short)f->k[10 + i], a = (short)f->k[15 + i];
    k[i] = wasm_i16x8_make(b, g, r, a, b, g, r, a);
  }
  short o[4];
  for (int i = 0; i < 4; i++) {
    float v = f->m[5 * i + 4] * 4;
    o[i] = (short)((v == v ? (int)__builtin_rintf(v) : 0) + 2);
  }
  k[4] = wasm_i16x8_make(o[2], o[1], o[0], o[3], o[2], o[1], o[0], o[3]);
  v128_t zero = wasm_u16x8_load8x8(&(uint32_t[2]){fill, fill});
  for (int y = 0; y < h; y++, s += ss, d += ds) {
    int x = 0;
    for (; x + 4 <= w; x += 4) {
      v128_t c = wasm_v128_load(s + x);
      wasm_v128_store(d + x, wasm_u8x16_narrow_i16x8(pair(wasm_u16x8_extend_low_u8x16(c), k, zero, ps, pd),
                                                     pair(wasm_u16x8_extend_high_u8x16(c), k, zero, ps, pd)));
    }
    for (; x < w; x++) {
      uint32_t c = s[x];
      if (!c) {
        d[x] = fill;
        continue;
      }
      if (ps) {
        c = _Z15UnMultiplyColorj(c);
      }
      v128_t o = two(wasm_u16x8_extend_low_u8x16(wasm_i32x4_splat((int)c)), k, 0, pd);
      wasm_v128_store32_lane(d + x, wasm_u8x16_narrow_i16x8(o, o), 0);
    }
  }
  return 1;
}

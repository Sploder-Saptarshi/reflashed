/* The box blur pass on one channel, sixteen rows at a time (box_blur.h): the alpha that drop shadows, glows
 * and bevels blur. */
#include "box_blur.h"

static inline void transpose16(v128_t *r) {
  v128_t t[16];
#define ROUND(a, b)                                                                                         \
  for (int i = 0; i < 8; i++) {                                                                             \
    b[2 * i] = wasm_i8x16_shuffle(a[i], a[i + 8], 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23);  \
    b[2 * i + 1] = wasm_i8x16_shuffle(a[i], a[i + 8], 8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, \
                                      15, 31);                                                              \
  }
  ROUND(r, t) ROUND(t, r) ROUND(r, t) ROUND(t, r)
}

static inline v128_t divide(v128_t lo, v128_t hi, v128_t mul, uint32_t shift) {
  if (shift) {
    v128_t m = wasm_i16x8_const_splat(255);
    return wasm_u8x16_narrow_i16x8(wasm_v128_and(wasm_u16x8_shr(lo, shift), m),
                                   wasm_v128_and(wasm_u16x8_shr(hi, shift), m));
  }
#define PART(half, v) wasm_u32x4_shr(wasm_i32x4_mul(wasm_u32x4_extend_##half##_u16x8(v), mul), 24)
  return wasm_u8x16_narrow_i16x8(wasm_i16x8_narrow_i32x4(PART(low, lo), PART(high, lo)),
                                 wasm_i16x8_narrow_i32x4(PART(low, hi), PART(high, hi)));
}

static inline __attribute__((always_inline)) void blur_strip(const v128_t *src, uint8_t *dst, int step,
                                                             int rows, uint32_t w, const BlurParams *p,
                                                             const uint32_t shift) {
  const v128_t mul = wasm_i32x4_splat((int)p->mul), weight_in = wasm_i16x8_splat((short)p->weight_in),
               weight_out = wasm_i16x8_splat((short)p->weight_out), start = wasm_i16x8_splat((short)p->start);
  const uint32_t n = p->radius, sum_shift = p->sum_shift;
  v128_t first_lo = LO(src[0]), first_hi = HI(src[0]), sum_lo = wasm_i16x8_mul(first_lo, start),
         sum_hi = wasm_i16x8_mul(first_hi, start);
  for (uint32_t i = 0; i < n; i++) {
    sum_lo = wasm_i16x8_add(sum_lo, wasm_i16x8_shl(wasm_i16x8_sub(LO(src[i]), first_lo), sum_shift));
    sum_hi = wasm_i16x8_add(sum_hi, wasm_i16x8_shl(wasm_i16x8_sub(HI(src[i]), first_hi), sum_shift));
  }
#define STEP(IN, OUT)                                                                       \
  do {                                                                                      \
    v128_t in = (IN), ou = (OUT), il = LO(in), ih = HI(in), ol = LO(ou), oh = HI(ou);       \
    v128_t v = divide(wasm_i16x8_sub(wasm_i16x8_add(sum_lo, wasm_i16x8_mul(il, weight_in)), \
                                     wasm_i16x8_mul(ol, weight_out)),                       \
                      wasm_i16x8_sub(wasm_i16x8_add(sum_hi, wasm_i16x8_mul(ih, weight_in)), \
                                     wasm_i16x8_mul(oh, weight_out)),                       \
                      mul, shift);                                                          \
    if (rows == 16)                                                                         \
      wasm_v128_store(dst, v);                                                              \
    else {                                                                                  \
      uint8_t t[16];                                                                        \
      wasm_v128_store(t, v);                                                                \
      for (int r = 0; r < rows; r++)                                                        \
        dst[r] = t[r];                                                                      \
    }                                                                                       \
    sum_lo = wasm_i16x8_add(sum_lo, wasm_i16x8_shl(wasm_i16x8_sub(il, ol), sum_shift));     \
    sum_hi = wasm_i16x8_add(sum_hi, wasm_i16x8_shl(wasm_i16x8_sub(ih, oh), sum_shift));     \
    dst += step;                                                                            \
  } while (0)
  for (uint32_t i = 0; i < n; i++) {
    STEP(src[i + n], src[0]);
  }
  for (uint32_t i = 0; i < p->middle; i++) {
    STEP(src[i + p->span], src[i]);
  }
  for (uint32_t i = w - 2 * n; i < w - n; i++) {
    STEP(src[w - 1], src[i]);
  }
}

void BoxBlurPassByte(uint8_t *src, int src_stride, uint8_t *dst, int dst_stride, uint32_t w, uint32_t h,
                     double blur, int quality) {
  if (!w || !h) {
    return;
  }
  BlurParams p;
  _Bool on = getBlurParams(blur, (int)w, &p);
  if (on && quality <= 0) {
    return;
  }
  uint32_t cols = (w + 15) & ~15u;
  v128_t *buf = malloc((size_t)cols * 32 + 16);
  if (!buf) {
    return;
  }
  v128_t *a = (v128_t *)(((uintptr_t)buf + 15) & ~15u), *b = a + cols;
  for (uint32_t y = 0; y < h; y += 16, dst += 16, src += 16 * (size_t)src_stride) {
    int rows = h - y < 16 ? (int)(h - y) : 16;
    const uint8_t *r[16];
    v128_t any = wasm_i32x4_const_splat(0);
    for (int k = 0; k < 16; k++) {
      r[k] = src + (size_t)(k < rows ? k : 0) * src_stride;
    }
    uint32_t x = 0;
    for (; x + 16 <= w; x += 16) {
      v128_t o = a[x] = wasm_v128_load(r[0] + x);
      for (int k = 1; k < 16; k++) {
        v128_t v = wasm_v128_load(r[k] + x);
        a[x + k] = v;
        o = wasm_v128_or(o, v);
      }
      if (wasm_v128_any_true(o)) {
        transpose16(a + x);
        any = wasm_v128_or(any, o);
      }
    }
    for (; x < w; x++) {
      uint8_t t[16];
      for (int k = 0; k < 16; k++) {
        t[k] = r[k][x];
      }
      a[x] = wasm_v128_load(t);
      any = wasm_v128_or(any, a[x]);
    }
    if (!on || !wasm_v128_any_true(any)) { /* too small to blur, or nothing there: copied */
      uint8_t *d = dst;
      for (x = 0; x < w; x++, d += dst_stride) {
        __builtin_memcpy(d, a + x, rows);
      }
      continue;
    }
    v128_t *s = a, *t = b;
    for (int q = 0; q < quality; q++) {
      int last = q == quality - 1, step = last ? dst_stride : 16, rr = last ? rows : 16;
      uint8_t *d = last ? dst : (uint8_t *)t;
      if (p.shift) {
        blur_strip(s, d, step, rr, w, &p, p.shift);
      } else if (rr == 16) {
        blur_strip(s, d, step, 16, w, &p, 0);
      } else {
        blur_strip(s, d, step, rr, w, &p, 0);
      }
      v128_t *z = s;
      s = t;
      t = z;
    }
  }
  free(buf);
}

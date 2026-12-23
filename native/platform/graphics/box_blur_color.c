/* The box blur pass on colours, four rows at a time (box_blur.h). */
#include "box_blur.h"

/* four pixels of four rows <-> one vector per column */
#define TRANSPOSE4(a, b, c, d)                                                                   \
  do {                                                                                           \
    v128_t t0 = wasm_i32x4_shuffle(a, b, 0, 4, 1, 5), t1 = wasm_i32x4_shuffle(c, d, 0, 4, 1, 5), \
           t2 = wasm_i32x4_shuffle(a, b, 2, 6, 3, 7), t3 = wasm_i32x4_shuffle(c, d, 2, 6, 3, 7); \
    a = wasm_i64x2_shuffle(t0, t1, 0, 2);                                                        \
    b = wasm_i64x2_shuffle(t0, t1, 1, 3);                                                        \
    c = wasm_i64x2_shuffle(t2, t3, 0, 2);                                                        \
    d = wasm_i64x2_shuffle(t2, t3, 1, 3);                                                        \
  } while (0)

static inline void put(uint8_t *d, v128_t v, int rows) {
  if (rows == 4) {
    wasm_v128_store(d, v);
    return;
  }
  uint32_t t[4];
  wasm_v128_store(t, v);
  for (int r = 0; r < rows; r++) {
    ((uint32_t *)d)[r] = t[r];
  }
}

/* The sums of a pixel are 16 bits per channel: lo has those of rows 0 and 1, hi those of rows 2 and 3.
 * This divides them by the total weight; a pixel whose alpha comes out below 1 is 0, as in AIR. */
static inline __attribute__((always_inline)) v128_t divide(v128_t lo, v128_t hi, v128_t mul, uint32_t shift) {
  v128_t alpha = wasm_i16x8_shuffle(lo, hi, 3, 3, 7, 7, 11, 11, 15, 15), px;
  if (shift) {
    v128_t m = wasm_i16x8_const_splat(255);
    px = wasm_u8x16_narrow_i16x8(wasm_v128_and(wasm_u16x8_shr(lo, shift), m),
                                 wasm_v128_and(wasm_u16x8_shr(hi, shift), m));
  } else {
    v128_t a = wasm_u32x4_shr(wasm_i32x4_mul(wasm_u32x4_extend_low_u16x8(lo), mul), 24),
           b = wasm_u32x4_shr(wasm_i32x4_mul(wasm_u32x4_extend_high_u16x8(lo), mul), 24);
    v128_t c = wasm_u32x4_shr(wasm_i32x4_mul(wasm_u32x4_extend_low_u16x8(hi), mul), 24),
           d = wasm_u32x4_shr(wasm_i32x4_mul(wasm_u32x4_extend_high_u16x8(hi), mul), 24);
    px = wasm_u8x16_narrow_i16x8(wasm_i16x8_narrow_i32x4(a, b), wasm_i16x8_narrow_i32x4(c, d));
  }
  return wasm_v128_andnot(px, wasm_i32x4_eq(alpha, wasm_i32x4_const_splat(0)));
}

static inline __attribute__((always_inline)) void blur_strip(const v128_t *src, uint8_t *dst, int step,
                                                             int rows, uint32_t w, const BlurParams *p,
                                                             const uint32_t shift) {
  const v128_t mul = wasm_i32x4_splat((int)p->mul), weight_in = wasm_i16x8_splat((short)p->weight_in),
               weight_out = wasm_i16x8_splat((short)p->weight_out);
  const uint32_t n = p->radius, sum_shift = p->sum_shift;
  v128_t first_lo = LO(src[0]), first_hi = HI(src[0]), start = wasm_i16x8_splat((short)p->start);
  v128_t sum_lo = wasm_i16x8_mul(first_lo, start), sum_hi = wasm_i16x8_mul(first_hi, start);
  for (uint32_t i = 0; i < n; i++) {
    sum_lo = wasm_i16x8_add(sum_lo, wasm_i16x8_shl(wasm_i16x8_sub(LO(src[i]), first_lo), sum_shift));
    sum_hi = wasm_i16x8_add(sum_hi, wasm_i16x8_shl(wasm_i16x8_sub(HI(src[i]), first_hi), sum_shift));
  }
#define STEP(IN, OUT)                                                                   \
  do {                                                                                  \
    v128_t in = (IN), ou = (OUT), il = LO(in), ih = HI(in), ol = LO(ou), oh = HI(ou);   \
    put(dst,                                                                            \
        divide(wasm_i16x8_sub(wasm_i16x8_add(sum_lo, wasm_i16x8_mul(il, weight_in)),    \
                              wasm_i16x8_mul(ol, weight_out)),                          \
               wasm_i16x8_sub(wasm_i16x8_add(sum_hi, wasm_i16x8_mul(ih, weight_in)),    \
                              wasm_i16x8_mul(oh, weight_out)),                          \
               mul, shift),                                                             \
        rows);                                                                          \
    sum_lo = wasm_i16x8_add(sum_lo, wasm_i16x8_shl(wasm_i16x8_sub(il, ol), sum_shift)); \
    sum_hi = wasm_i16x8_add(sum_hi, wasm_i16x8_shl(wasm_i16x8_sub(ih, oh), sum_shift)); \
    dst += step;                                                                        \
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

/* The pixels of a strip that are not 0 (transparent black), as a range of columns: [*lo, *hi). */
static void extent(const uint8_t *r0, const uint8_t *r1, const uint8_t *r2, const uint8_t *r3, uint32_t w,
                   uint32_t *lo, uint32_t *hi) {
#define ANY(x)                                                                                              \
  wasm_v128_any_true(wasm_v128_or(wasm_v128_or(wasm_v128_load(r0 + 4 * (x)), wasm_v128_load(r1 + 4 * (x))), \
                                  wasm_v128_or(wasm_v128_load(r2 + 4 * (x)), wasm_v128_load(r3 + 4 * (x)))))
  uint32_t a = 0, b = w;
  if (w >= 4) {
    while (a + 4 <= w && !ANY(a)) {
      a += 4;
    }
    if (a + 4 > w) {
      if (a >= w || !ANY(w - 4)) {
        *lo = *hi = 0;
        return;
      }
    } else {
      while (b >= a + 8 && !ANY(b - 4)) {
        b -= 4;
      }
    }
  }
  *lo = a;
  *hi = b;
}

#define LINES 4 /* strips written together: 64 bytes, a cache line, of each output row */

void reflashed_box_blur(const uint8_t *src, int src_stride, uint8_t *dst, int dst_stride, uint32_t w,
                        uint32_t h, const BlurParams p, const _Bool on, int quality) {
  uint32_t cols = (w + 3) & ~3u, strips = (h + 3) / 4;
  char *buf = malloc((size_t)cols * 16 * (2 + LINES) + strips * 8 + 64);
  if (!buf) {
    return;
  }
  v128_t *a = (v128_t *)(((uintptr_t)buf + 63) & ~63u), *b = a + cols, *out = b + cols;

  struct {
    uint32_t lo, hi;
  } *ext = (void *)(out + (size_t)cols * LINES);

  /* a blurred layer is often mostly transparent (and can be thousands of pixels wide): the output is cleared
     a row at a time, and then only what the blur can reach from each strip's pixels is worked out */
  int sparse = !on || (p.radius && p.middle == w - 2 * p.radius);
  uint32_t reach = on ? p.radius * (uint32_t)quality : 0;
  if (sparse) {
    double work = 0;
    for (uint32_t k = 0; k < strips; k++) {
      uint32_t y = 4 * k, lo, hi, rows = h - y < 4 ? h - y : 4;
      const uint8_t *r0 = src + (size_t)y * src_stride, *r1 = rows > 1 ? r0 + src_stride : r0,
                    *r2 = rows > 2 ? r1 + src_stride : r0, *r3 = rows > 3 ? r2 + src_stride : r0;
      extent(r0, r1, r2, r3, w, &lo, &hi);
      if (hi) {
        lo = lo > reach ? (lo - reach) & ~3u : 0;
        hi = hi + reach < w ? hi + reach : w;
        if (on && hi - lo < 2 * p.radius + 8) {
          hi = lo + 2 * p.radius + 8;
          if (hi > w) {
            hi = w;
            lo = 0;
          }
        } /* the window must fit */
      }
      ext[k].lo = lo;
      ext[k].hi = hi;
      work += hi - lo;
    }
    sparse = work < 0.85 * w * strips;
    if (sparse) {
      if (dst_stride == (int)(4 * h)) {
        memset(dst, 0, (size_t)w * 4 * h);
      } else {
        for (uint32_t x = 0; x < w; x++) {
          memset(dst + (size_t)x * dst_stride, 0, 4 * h);
        }
      }
    }
  }
  for (uint32_t y = 0; y < h; y += 4 * LINES, dst += 16 * LINES) {
    uint32_t L = 0, R = w;
    int full = h - y >= 4 * LINES;
    if (sparse) {
      L = w;
      R = 0;
      for (uint32_t k = y / 4; k < y / 4 + LINES && k < strips; k++) {
        if (ext[k].hi) {
          if (ext[k].lo < L) {
            L = ext[k].lo;
          }
          if (ext[k].hi > R) {
            R = ext[k].hi;
          }
        }
      }
      if (R <= L) {
        continue;
      }
    }
    uint32_t n = R - L;
    for (uint32_t g = 0; g < LINES && y + 4 * g < h; g++) {
      uint32_t yy = y + 4 * g, x = 0;
      int rows = h - yy < 4 ? (int)(h - yy) : 4;
      uint8_t *d0 = full ? (uint8_t *)(out + g) : dst + (size_t)L * dst_stride + 16 * g;
      int ds = full ? 16 * LINES : dst_stride;
      const uint8_t *r0 = src + (size_t)yy * src_stride + 4 * L, *r1 = rows > 1 ? r0 + src_stride : r0,
                    *r2 = rows > 2 ? r1 + src_stride : r0, *r3 = rows > 3 ? r2 + src_stride : r0;
      if (sparse && !ext[yy / 4].hi) {
        if (full) {
          for (; x < n; x++) {
            out[x * LINES + g] = wasm_i32x4_const_splat(0);
          }
        }
        continue;
      }
      for (; x + 4 <= n; x += 4) {
        v128_t c0 = wasm_v128_load(r0 + 4 * x), c1 = wasm_v128_load(r1 + 4 * x),
               c2 = wasm_v128_load(r2 + 4 * x), c3 = wasm_v128_load(r3 + 4 * x);
        TRANSPOSE4(c0, c1, c2, c3);
        a[x] = c0;
        a[x + 1] = c1;
        a[x + 2] = c2;
        a[x + 3] = c3;
      }
      for (; x < n; x++) {
        a[x] = wasm_i32x4_make(((const int *)r0)[x], ((const int *)r1)[x], ((const int *)r2)[x],
                               ((const int *)r3)[x]);
      }
      if (!on) {
        for (x = 0; x < n; x++, d0 += ds) {
          put(d0, a[x], rows);
        }
        continue;
      } /* too small to blur: copied */
      BlurParams cropped = p;
      cropped.middle = p.middle - (w - n);
      v128_t *s = a, *t = b;
      for (int q = 0; q < quality; q++) {
        int last = q == quality - 1;
        uint8_t *d = last ? d0 : (uint8_t *)t;
        int step = last ? ds : 16, rr = last ? rows : 4;
        if (p.shift) {
          blur_strip(s, d, step, rr, n, &cropped, p.shift);
        } else if (rr == 4) {
          blur_strip(s, d, step, 4, n, &cropped, 0);
        } else {
          blur_strip(s, d, step, rr, n, &cropped, 0);
        }
        v128_t *z = s;
        s = t;
        t = z;
      }
    }
    if (full) {
      uint8_t *d = dst + (size_t)L * dst_stride;
      const v128_t *o = out;
      for (uint32_t x = 0; x < n; x++, d += dst_stride, o += LINES) {
        for (int g = 0; g < LINES; g++) {
          wasm_v128_store(d + 16 * g, o[g]);
        }
      }
    }
  }
  free(buf);
}

void BoxBlurPass(uint8_t *src, int src_stride, uint8_t *dst, int dst_stride, uint32_t w, uint32_t h,
                 double blur, int quality) {
  if (!w || !h) {
    return;
  }
  BlurParams p;
  _Bool on = getBlurParams(blur, (int)w, &p);
  if (!on || quality > 0) {
    reflashed_box_blur(src, src_stride, dst, dst_stride, w, h, p, on, quality);
  }
}

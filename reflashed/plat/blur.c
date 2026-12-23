/* The box blur pass of BlurFilter, GlowFilter and DropShadowFilter (AIR's BoxBlurPass in bmpfilters), four
 * rows at a time in SIMD128. AIR's own runs one row at a time and writes each output pixel into another line
 * (the pass transposes: the horizontal and the vertical blur are the same code), so a full-screen blur misses
 * the cache on every pixel. tools/air/irpatch.txt renames AIR's (air_orig_BoxBlurPass) and makes
 * getBlurParams, which picks the integer weights, callable. The pixels are the same as AIR's bit for bit:
 * tests/native/blur.spec.ts compares the two.
 *
 * The window: output i is (sum + wIn * src[i + n] - wOut * src[i - n]) / total, src clamped to the row, where
 * sum is the running sum of the full-weight pixels; then sum += (src[i + n] - src[i - n]) << shl. All of
 * AIR's special cases (weights that are powers of two) are this formula. Channel sums stay under 65536. */
#include <wasm_simd128.h>
#include <stddef.h>
#include <stdint.h>
void *malloc(size_t);
void free(void *);
void *memset(void *, int, size_t);

typedef struct {
  uint32_t n, span, shift, r3, r4, mul, start, shl, wIn, wOut, p10, p11, middle;
} blur_params; /* struct blur_params_t */

_Bool _ZL13getBlurParamsdiR13blur_params_t(double blur, int width, blur_params *p);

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

typedef struct {
  v128_t lo, hi;
} sums; /* u16 per channel: rows 0-1, rows 2-3 */

/* the sums divided by the total weight; a pixel whose alpha comes out below 1 is 0, as in AIR */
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

static inline __attribute__((always_inline)) void run(const v128_t *src, uint8_t *dst, int step, int rows,
                                                      uint32_t w, const blur_params *p,
                                                      const uint32_t shift) {
  const v128_t mul = wasm_i32x4_splat((int)p->mul), wIn = wasm_i16x8_splat((short)p->wIn),
               wOut = wasm_i16x8_splat((short)p->wOut);
  const uint32_t n = p->n, shl = p->shl;
#define LO(v) wasm_u16x8_extend_low_u8x16(v)
#define HI(v) wasm_u16x8_extend_high_u8x16(v)
  v128_t flo = LO(src[0]), fhi = HI(src[0]), start = wasm_i16x8_splat((short)p->start);
  v128_t slo = wasm_i16x8_mul(flo, start), shi = wasm_i16x8_mul(fhi, start);
  for (uint32_t i = 0; i < n; i++) {
    slo = wasm_i16x8_add(slo, wasm_i16x8_shl(wasm_i16x8_sub(LO(src[i]), flo), shl));
    shi = wasm_i16x8_add(shi, wasm_i16x8_shl(wasm_i16x8_sub(HI(src[i]), fhi), shl));
  }
#define STEP(IN, OUT)                                                                                       \
  do {                                                                                                      \
    v128_t in = (IN), ou = (OUT), il = LO(in), ih = HI(in), ol = LO(ou), oh = HI(ou);                       \
    put(dst,                                                                                                \
        divide(wasm_i16x8_sub(wasm_i16x8_add(slo, wasm_i16x8_mul(il, wIn)), wasm_i16x8_mul(ol, wOut)),      \
               wasm_i16x8_sub(wasm_i16x8_add(shi, wasm_i16x8_mul(ih, wIn)), wasm_i16x8_mul(oh, wOut)), mul, \
               shift),                                                                                      \
        rows);                                                                                              \
    slo = wasm_i16x8_add(slo, wasm_i16x8_shl(wasm_i16x8_sub(il, ol), shl));                                 \
    shi = wasm_i16x8_add(shi, wasm_i16x8_shl(wasm_i16x8_sub(ih, oh), shl));                                 \
    dst += step;                                                                                            \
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

static void pass(const uint8_t *src, int srcStride, uint8_t *dst, int dstStride, uint32_t w, uint32_t h,
                 const blur_params p, const _Bool on, int quality) {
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
  int sparse = !on || (p.n && p.middle == w - 2 * p.n);
  uint32_t reach = on ? p.n * (uint32_t)quality : 0;
  if (sparse) {
    double work = 0;
    for (uint32_t k = 0; k < strips; k++) {
      uint32_t y = 4 * k, lo, hi, rows = h - y < 4 ? h - y : 4;
      const uint8_t *r0 = src + (size_t)y * srcStride, *r1 = rows > 1 ? r0 + srcStride : r0,
                    *r2 = rows > 2 ? r1 + srcStride : r0, *r3 = rows > 3 ? r2 + srcStride : r0;
      extent(r0, r1, r2, r3, w, &lo, &hi);
      if (hi) {
        lo = lo > reach ? (lo - reach) & ~3u : 0;
        hi = hi + reach < w ? hi + reach : w;
        if (on && hi - lo < 2 * p.n + 8) {
          hi = lo + 2 * p.n + 8;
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
      if (dstStride == (int)(4 * h)) {
        memset(dst, 0, (size_t)w * 4 * h);
      } else {
        for (uint32_t x = 0; x < w; x++) {
          memset(dst + (size_t)x * dstStride, 0, 4 * h);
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
      uint8_t *d0 = full ? (uint8_t *)(out + g) : dst + (size_t)L * dstStride + 16 * g;
      int ds = full ? 16 * LINES : dstStride;
      const uint8_t *r0 = src + (size_t)yy * srcStride + 4 * L, *r1 = rows > 1 ? r0 + srcStride : r0,
                    *r2 = rows > 2 ? r1 + srcStride : r0, *r3 = rows > 3 ? r2 + srcStride : r0;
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
      blur_params q1 = p;
      q1.middle = p.middle - (w - n);
      v128_t *s = a, *t = b;
      for (int q = 0; q < quality; q++) {
        int last = q == quality - 1;
        uint8_t *d = last ? d0 : (uint8_t *)t;
        int step = last ? ds : 16, rr = last ? rows : 4;
        if (p.shift) {
          run(s, d, step, rr, n, &q1, p.shift);
        } else if (rr == 4) {
          run(s, d, step, 4, n, &q1, 0);
        } else {
          run(s, d, step, rr, n, &q1, 0);
        }
        v128_t *z = s;
        s = t;
        t = z;
      }
    }
    if (full) {
      uint8_t *d = dst + (size_t)L * dstStride;
      const v128_t *o = out;
      for (uint32_t x = 0; x < n; x++, d += dstStride, o += LINES) {
        for (int g = 0; g < LINES; g++) {
          wasm_v128_store(d + 16 * g, o[g]);
        }
      }
    }
  }
  free(buf);
}

void _ZL11BoxBlurPassPhiS_ijjdi(uint8_t *src, int srcStride, uint8_t *dst, int dstStride, uint32_t w,
                                uint32_t h, double blur, int quality) {
  if (!w || !h) {
    return;
  }
  blur_params p;
  _Bool on = _ZL13getBlurParamsdiR13blur_params_t(blur, (int)w, &p);
  if (!on || quality > 0) {
    pass(src, srcStride, dst, dstStride, w, h, p, on, quality);
  }
}

/* BlurFilter::DoSimpleBlur: both passes, by way of a turned picture as big as the whole. For big pictures (a
 * blurred background can have 40 million pixels) that one is made a band of columns at a time: the blur of a
 * column needs no more than its neighbours within reach, and the sums are whole numbers, so the pixels are
 * the same. air_blur_temp gives the filter a token block in place of the big one, the first call is only
 * noted, and the second does the work. */
#define BIG_TEMP (8u << 20)
void *_ZN4MMgc11FixedMalloc14OutOfLineAllocEmNS_15FixedMallocOptsE(void *heap, unsigned long n, int opts);

static struct {
  uint8_t *src;
  int stride;
  double blur;
  int quality;
  void *token;
} first;

void *air_blur_temp(void *heap, unsigned long n, int opts) {
  void *p = _ZN4MMgc11FixedMalloc14OutOfLineAllocEmNS_15FixedMallocOptsE(heap, n > BIG_TEMP ? 16 : n, opts);
  first.token = n > BIG_TEMP ? p : 0;
  return p;
}

static void down(uint8_t *dst, int ds, uint32_t h, uint32_t w, double blur, int quality);

/* both of its calls: across from the picture into the turned one, and from there down into the result */
void air_blur_pass(uint8_t *src, int ss, uint8_t *dst, int ds, uint32_t w, uint32_t h, double blur,
                   int quality) {
  if (first.token && dst == first.token) {
    first.src = src;
    first.stride = ss;
    first.blur = blur;
    first.quality = quality;
  } else if (first.token && src == first.token) {
    down(dst, ds, w, h, blur, quality);
  } else {
    _ZL11BoxBlurPassPhiS_ijjdi(src, ss, dst, ds, w, h, blur, quality);
  }
}

static void down(uint8_t *dst, int ds, uint32_t h, uint32_t w, double blur, int quality) {
  uint8_t *src = first.src;
  int ss = first.stride;
  first.token = 0;
  if (!w || !h || quality <= 0 || first.quality <= 0) {
    return;
  }
  blur_params p;
  _Bool on = _ZL13getBlurParamsdiR13blur_params_t(first.blur, (int)w, &p);
  uint32_t reach = on ? p.n * (uint32_t)quality : 0, band = reach * 4 > 1024 ? reach * 4 : 1024;
  _Bool whole = (on && (!p.n || p.middle != w - 2 * p.n)) || band >= w,
        overlap = src < dst + (size_t)ds * h && dst < src + (size_t)ss * h;
  /* onto itself (the usual case): a band is read from a copy, which keeps the columns that the band before it
   * has overwritten */
  _Bool itself = overlap && src == dst && ss == ds;
  if (overlap && !itself) {
    whole = 1;
  }
  if (whole) {
    band = w;
    itself = 0;
  }
  uint32_t most = (band + 2 * reach < w ? band + 2 * reach : w) + 16, cl = 0,
           cr = 0; /* the copy holds columns cl to cr */
  uint8_t *t = malloc((size_t)most * 4 * h * (itself ? 2 : 1)), *c = t + (size_t)most * 4 * h;
  if (!t) {
    return;
  }
  for (uint32_t x = 0; x < w; x += band) {
    uint32_t end = w - x > band ? x + band : w, l = !whole && x > reach ? (x - reach) & ~3u : 0,
             r = w - end > reach ? end + reach : w;
    if (!whole && on && r - l < 2 * p.n + 8) {
      l = r - 2 * p.n - 8; /* the window must fit (band >= w otherwise) */
    }
    blur_params q = p;
    if (on) {
      q.middle = p.middle - (w - (r - l));
    }
    const uint8_t *from = src + 4 * (size_t)l;
    int fs = ss;
    if (itself) {
      fs = (int)(4 * most);
      for (uint32_t y = 0; y < h; y++) {
        uint8_t *row = c + (size_t)y * fs;
        if (cr > l) {
          __builtin_memmove(row, row + 4 * (size_t)(l - cl), 4 * (size_t)(cr - l));
        }
        __builtin_memcpy(row + 4 * (size_t)((cr > l ? cr : l) - l),
                         src + (size_t)y * ss + 4 * (size_t)(cr > l ? cr : l),
                         4 * (size_t)(r - (cr > l ? cr : l)));
      }
      cl = l;
      cr = r;
      from = c;
    }
    pass(from, fs, t, (int)(4 * h), r - l, h, q, on, quality);
    _ZL11BoxBlurPassPhiS_ijjdi(t + (size_t)(x - l) * 4 * h, (int)(4 * h), dst + 4 * (size_t)x, ds, h, end - x,
                               blur, quality);
  }
  free(t);
}

/* The same pass on one channel (AIR's BoxBlurPassByte: the alpha that drop shadows, glows and bevels blur),
 * sixteen rows at a time. */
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

static inline v128_t divide1(v128_t lo, v128_t hi, v128_t mul, uint32_t shift) {
  if (shift) {
    v128_t m = wasm_i16x8_const_splat(255);
    return wasm_u8x16_narrow_i16x8(wasm_v128_and(wasm_u16x8_shr(lo, shift), m),
                                   wasm_v128_and(wasm_u16x8_shr(hi, shift), m));
  }
#define PART(half, v) wasm_u32x4_shr(wasm_i32x4_mul(wasm_u32x4_extend_##half##_u16x8(v), mul), 24)
  return wasm_u8x16_narrow_i16x8(wasm_i16x8_narrow_i32x4(PART(low, lo), PART(high, lo)),
                                 wasm_i16x8_narrow_i32x4(PART(low, hi), PART(high, hi)));
}

static inline __attribute__((always_inline)) void run1(const v128_t *src, uint8_t *dst, int step, int rows,
                                                       uint32_t w, const blur_params *p,
                                                       const uint32_t shift) {
  const v128_t mul = wasm_i32x4_splat((int)p->mul), wIn = wasm_i16x8_splat((short)p->wIn),
               wOut = wasm_i16x8_splat((short)p->wOut), start = wasm_i16x8_splat((short)p->start);
  const uint32_t n = p->n, shl = p->shl;
  v128_t flo = LO(src[0]), fhi = HI(src[0]), slo = wasm_i16x8_mul(flo, start),
         shi = wasm_i16x8_mul(fhi, start);
  for (uint32_t i = 0; i < n; i++) {
    slo = wasm_i16x8_add(slo, wasm_i16x8_shl(wasm_i16x8_sub(LO(src[i]), flo), shl));
    shi = wasm_i16x8_add(shi, wasm_i16x8_shl(wasm_i16x8_sub(HI(src[i]), fhi), shl));
  }
#define STEP1(IN, OUT)                                                                                       \
  do {                                                                                                       \
    v128_t in = (IN), ou = (OUT), il = LO(in), ih = HI(in), ol = LO(ou), oh = HI(ou);                        \
    v128_t v = divide1(                                                                                      \
        wasm_i16x8_sub(wasm_i16x8_add(slo, wasm_i16x8_mul(il, wIn)), wasm_i16x8_mul(ol, wOut)),              \
        wasm_i16x8_sub(wasm_i16x8_add(shi, wasm_i16x8_mul(ih, wIn)), wasm_i16x8_mul(oh, wOut)), mul, shift); \
    if (rows == 16)                                                                                          \
      wasm_v128_store(dst, v);                                                                               \
    else {                                                                                                   \
      uint8_t t[16];                                                                                         \
      wasm_v128_store(t, v);                                                                                 \
      for (int r = 0; r < rows; r++)                                                                         \
        dst[r] = t[r];                                                                                       \
    }                                                                                                        \
    slo = wasm_i16x8_add(slo, wasm_i16x8_shl(wasm_i16x8_sub(il, ol), shl));                                  \
    shi = wasm_i16x8_add(shi, wasm_i16x8_shl(wasm_i16x8_sub(ih, oh), shl));                                  \
    dst += step;                                                                                             \
  } while (0)
  for (uint32_t i = 0; i < n; i++) {
    STEP1(src[i + n], src[0]);
  }
  for (uint32_t i = 0; i < p->middle; i++) {
    STEP1(src[i + p->span], src[i]);
  }
  for (uint32_t i = w - 2 * n; i < w - n; i++) {
    STEP1(src[w - 1], src[i]);
  }
}

void _ZL15BoxBlurPassBytePhiS_ijjdi(uint8_t *src, int srcStride, uint8_t *dst, int dstStride, uint32_t w,
                                    uint32_t h, double blur, int quality) {
  if (!w || !h) {
    return;
  }
  blur_params p;
  _Bool on = _ZL13getBlurParamsdiR13blur_params_t(blur, (int)w, &p);
  if (on && quality <= 0) {
    return;
  }
  uint32_t cols = (w + 15) & ~15u;
  v128_t *buf = malloc((size_t)cols * 32 + 16);
  if (!buf) {
    return;
  }
  v128_t *a = (v128_t *)(((uintptr_t)buf + 15) & ~15u), *b = a + cols;
  for (uint32_t y = 0; y < h; y += 16, dst += 16, src += 16 * (size_t)srcStride) {
    int rows = h - y < 16 ? (int)(h - y) : 16;
    const uint8_t *r[16];
    v128_t any = wasm_i32x4_const_splat(0);
    for (int k = 0; k < 16; k++) {
      r[k] = src + (size_t)(k < rows ? k : 0) * srcStride;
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
      for (x = 0; x < w; x++, d += dstStride) {
        __builtin_memcpy(d, a + x, rows);
      }
      continue;
    }
    v128_t *s = a, *t = b;
    for (int q = 0; q < quality; q++) {
      int last = q == quality - 1, step = last ? dstStride : 16, rr = last ? rows : 16;
      uint8_t *d = last ? dst : (uint8_t *)t;
      if (p.shift) {
        run1(s, d, step, rr, w, &p, p.shift);
      } else if (rr == 16) {
        run1(s, d, step, 16, w, &p, 0);
      } else {
        run1(s, d, step, rr, w, &p, 0);
      }
      v128_t *z = s;
      s = t;
      t = z;
    }
  }
  free(buf);
}

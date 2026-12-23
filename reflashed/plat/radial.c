/* Radial gradients as Flash Player for Windows draws them. AIR's ARM code drops the fraction of x and y
 * before it takes the distance, and estimates square roots with NEON's instructions; Windows adds up the
 * squared distance in floats, pixel after pixel, and estimates its root with SSE's rsqrtss and rcpss. Read
 * from the 32-bit debug projector; tests/adobe/src/convolve compares them. tools/air/irpatch.txt renames
 * AIR's. */
#include <wasm_simd128.h>
#include <stdint.h>

typedef struct {
  uint16_t b, g, r, a;
} RGBI;

#define I32(p, o) (*(int32_t *)((char *)(p) + (o)))
/* RColor: 12 its colour, 20 raster, 80 gradient; CRaster: 64 y; gradient: 4 type, 36 matrix, 148 the 257
 * colours, 156 flags, 158 focal point */
#define GRAD(c) ((const char *)I32(c, 80))
#define COLORS(g) ((const uint32_t *)I32(g, 148))
extern void (*_ZN7CRaster25fixedMatrixTransformPointE)(const void *, const int *, int *);
int _ZNK6SPOINT6LengthEv(const int *);

/* rcpss(rsqrtss(x)) of Intel's processors: rsqrtss looks at 10 bits of the fraction and the lowest of the
 * exponent, rcpss at 11; both give the middle of that interval to 1/8192 (checked against the instructions
 * for every float in 1..4) */
static uint32_t roots[2048];

static inline double r13(double v) {
  return __builtin_floor(v * 8192 + .5) / 8192;
}

static __attribute__((noinline)) void fill(void) {
  for (int i = 0; i < 2048; i++) {
    double r = 2 * r13(1 / __builtin_sqrt((1 + ((i & 1023) + .5) / 1024) * (1 + (i >> 10)))),
           m = 1 + (__builtin_floor((r - 1) * 2048) + .5) / 2048;
    float f = 2 * r13(1 / m);
    __builtin_memcpy(&roots[i], &f, 4);
  }
}

static inline v128_t root4(v128_t x) { /* x >= 0 */
  v128_t e = wasm_i32x4_sub(wasm_u32x4_shr(x, 23), wasm_i32x4_const_splat(127));
  v128_t i = wasm_v128_or(wasm_v128_and(wasm_u32x4_shr(x, 13), wasm_i32x4_const_splat(1023)),
                          wasm_i32x4_shl(wasm_v128_and(e, wasm_i32x4_const_splat(1)), 10));
  v128_t r = wasm_v128_load32_zero(&roots[wasm_i32x4_extract_lane(i, 0)]);
  r = wasm_v128_load32_lane(&roots[wasm_i32x4_extract_lane(i, 1)], r, 1);
  r = wasm_v128_load32_lane(&roots[wasm_i32x4_extract_lane(i, 2)], r, 2);
  r = wasm_v128_load32_lane(&roots[wasm_i32x4_extract_lane(i, 3)], r, 3);
  r = wasm_i32x4_add(r, wasm_i32x4_shl(wasm_i32x4_shr(e, 1), 23));
  return wasm_v128_andnot(r, wasm_i32x4_eq(e, wasm_i32x4_const_splat(-127)));
}

/* minss, maxss: the second operand wins when the first is not a number */
static inline v128_t lo4(v128_t a, float b) {
  return wasm_f32x4_pmin(wasm_f32x4_splat(b), a);
}

static inline v128_t hi4(v128_t a, float b) {
  return wasm_f32x4_pmax(wasm_f32x4_splat(b), a);
}

/* cvttss2si: 80000000 for what does not fit */
static inline v128_t whole4(v128_t v) {
  v128_t over = wasm_v128_not(wasm_f32x4_lt(wasm_f32x4_abs(v), wasm_f32x4_const_splat(2147483648.f)));
  return wasm_v128_bitselect(wasm_i32x4_const_splat((int)0x80000000), wasm_i32x4_trunc_sat_f32x4(v), over);
}

static inline void put4(RGBI *o, const uint32_t *t, v128_t i, int n) {
  v128_t c = wasm_v128_load32_zero(&t[wasm_i32x4_extract_lane(i, 0)]);
  c = wasm_v128_load32_lane(&t[wasm_i32x4_extract_lane(i, 1)], c, 1);
  c = wasm_v128_load32_lane(&t[wasm_i32x4_extract_lane(i, 2)], c, 2);
  c = wasm_v128_load32_lane(&t[wasm_i32x4_extract_lane(i, 3)], c, 3);
  v128_t a = wasm_u16x8_extend_low_u8x16(c), b = wasm_u16x8_extend_high_u8x16(c);
  if (n >= 4) {
    wasm_v128_store(o, a);
    wasm_v128_store(o + 2, b);
    return;
  }
  if (n >= 2) {
    wasm_v128_store(o, a);
    o += 2;
    a = b;
  }
  if (n & 1) {
    wasm_v128_store64_lane(o, a, 0);
  }
}

static inline void put(RGBI *o, uint32_t c) {
  wasm_v128_store64_lane(o, wasm_u16x8_extend_low_u8x16(wasm_i32x4_splat(c)), 0);
}

static inline void start(const char *color, int x, int p[2]) {
  p[0] = x << 8;
  p[1] = I32(I32(color, 20), 64) << 8;
  _ZN7CRaster25fixedMatrixTransformPointE(GRAD(color) + 36, p, p);
}

static inline float focal(const char *g) {
  int f = *(int16_t *)(g + 158);
  return f < -250 ? -250 : f > 250 ? 250 : f;
}

static void row(const char *color, int n, RGBI *o, const int p[2]) { /* reflect, repeat or a focal point */
  const char *g = GRAD(color);
  const uint32_t *t = COLORS(g);
  int spread = *(uint8_t *)(g + 156) & 12;
  float f = focal(g), inv = 65536.f / (65536.f - f * f), y = p[1] * 0x1p-14f, x = p[0] * 0x1p-14f - f,
        dy = (I32(g, 40) >> 8) * 0x1p-14f, dx = (I32(g, 36) >> 8) * 0x1p-14f;
  float ddc = (dx * dx + dy * dy) * inv, dc = ddc + (dy * y + x * dx) * 2 * inv, c = (y * y + x * x) * inv,
        k = f * inv, a = x * k / 256, da = k * dx / 256;
  ddc *= 2;
  c += a * a;
  ddc += 2 * (da * da);
  dc += da * da;
  dc += 2 * a * da;
  _Bool exact = f < -127 || f > 127;
  for (; n > 0; n -= 4, o += 4) {
    float cs[4], as[4];
    for (int i = 0; i < 4; i++) {
      cs[i] = c;
      as[i] = a;
      a += da;
      c += dc;
      dc += ddc;
    }
    v128_t v = hi4(wasm_f32x4_make(cs[0], cs[1], cs[2], cs[3]), 0), i;
    v = wasm_f32x4_add(exact ? wasm_f32x4_sqrt(v) : root4(v), wasm_f32x4_make(as[0], as[1], as[2], as[3]));
    if (!spread) {
      i = wasm_i32x4_trunc_sat_f32x4(hi4(lo4(v, 256), 0));
    } else {
      i = whole4(v);
      if (spread == 4) {
        i = wasm_v128_xor(i, wasm_i32x4_shr(wasm_i32x4_shl(i, 23), 31));
      }
      i = wasm_v128_and(i, wasm_i32x4_const_splat(255));
    }
    put4(o, t, i, n);
  }
}

void _ZN7CRaster28BuildFocalRadialGradientSlabEPK6RColoriiP4RGBI(const char *color, int x0, int x1, RGBI *o) {
  if (x1 <= x0) {
    return;
  }
  if (!roots[0]) {
    fill();
  }
  int p[2];
  start(color, x0, p);
  if (COLORS(GRAD(color))) {
    row(color, x1 - x0, o, p);
  }
}

void _ZN7CRaster23BuildRadialGradientSlabEPK6RColoriiP4RGBI(const char *color, int x0, int x1, RGBI *o) {
  int n = x1 - x0, p[2];
  if (n < 1) {
    return;
  }
  if (!roots[0]) {
    fill();
  }
  start(color, x0, p);
  const char *g = GRAD(color);
  const uint32_t *t = COLORS(g);
  if (!t) {
    return;
  }
  if (*(uint8_t *)(g + 156) & 12) {
    row(color, n, o, p);
    return;
  }
  float x = p[0] * 0x1p-14f, y = p[1] * 0x1p-14f, dx = (I32(g, 36) >> 8) * 0x1p-14f,
        dy = (I32(g, 40) >> 8) * 0x1p-14f;
  float ddc = dy * dy + dx * dx, dc = ddc + (dx * x + dy * y) * 2, c = x * x + y * y;
  ddc *= 2;
  for (; n > 0; n -= 4, o += 4) {
    float cs[4];
    for (int i = 0; i < 4; i++) {
      c = c > .001f ? c : .001f;
      cs[i] = c;
      c += dc;
      dc += ddc;
    }
    put4(o, t,
         wasm_i32x4_trunc_sat_f32x4(hi4(lo4(root4(wasm_f32x4_make(cs[0], cs[1], cs[2], cs[3])), 256), .001f)),
         n);
  }
}

/* one pixel, on an antialiased edge */
void _ZN7CRaster17CalcGradientPixelEP6RColori(char *color, int x) {
  int p[2], i;
  start(color, x, p);
  const char *g = GRAD(color);
  const uint32_t *t = COLORS(g);
  if (!t) {
    return;
  }
  if (I32(g, 4) == 19) {
    double f = focal(g) * 0x1p-8, inv = 1 / (1 - f * f), X = p[0] * 0x1p-22 - f, Y = p[1] * 0x1p-22,
           a = X * f * inv;
    double v = __builtin_nearbyint((a + __builtin_sqrt((Y * Y + X * X) * inv + a * a)) * 256);
    i = v > -2147483648.0 && v < 2147483648.0 ? (int)v : (int)0x80000000;
  } else {
    i = I32(g, 4) == 18 ? _ZNK6SPOINT6LengthEv(p) >> 14 : (p[0] >> 15) + 128;
  }
  int spread = *(uint8_t *)(g + 156) & 12;
  if (spread == 4 || spread == 8) {
    i = (spread == 4 && i & 256 ? ~i : i) & 255;
  } else {
    i = i < 0 ? 0 : i > 256 ? 256 : i;
  }
  put((RGBI *)(color + 12), t[i]);
}

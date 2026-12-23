/* The YUV to RGB conversion of video drawn by the software rasteriser, as desktop Flash Player's. AIR for iOS
 * converts with lookup tables; desktop Flash uses SIMD with the seven integer coefficients its
 * ColorConverter_t still carries here (offset 3072: luma offset, Y*128, RV, BU, GV, GU *64, 128), and the
 * tables only for a picture's last column, drawn straight from the decoder (whole pictures, of streams, have
 * none). The two differ by up to 2/255. Full-range luma is multiplied by 129/128 on the desktop, not 1. */
#include <stdint.h>
#include <wasm_simd128.h>

typedef struct {
  uint32_t y[256], v[256], u[256];
  int32_t k[7];
  int32_t space;
  uint8_t full;
} conv; /* ColorConverter_t */

typedef struct {
  int32_t id, w, h, flipped, rowbytes;
  uint8_t *bits;
} image; /* SMImage_t */

static inline int clamp(int v) {
  v >>= 7;
  return v < 0 ? 0 : v > 255 ? 255 : v;
}

static inline uint32_t simd_pixel(int Y, int U, int V, int off, int ky, int rv, int bu, int gv, int gu) {
  int l = (Y - off) * ky, u = U - 128, v = V - 128;
  return 0xff000000u | clamp(l + rv * v) << 16 | clamp(l - gu * u - gv * v) << 8 | clamp(l + bu * u);
}

#define PIXEL out[i] = simd_pixel(Y[x + i], U[(x + i) >> 1], V[(x + i) >> 1], off, ky, rv, bu, gv, gu)

/* n pixels from column x of the rows Y, U and V */
static void simd_run(const conv *c, const uint8_t *restrict Y, const uint8_t *restrict U,
                     const uint8_t *restrict V, uint32_t *restrict out, int x, int n) {
  const int off = c->k[0], ky = c->k[1] + c->full, rv = c->k[2] * 2, bu = c->k[3] * 2, gv = c->k[4] * 2,
            gu = c->k[5] * 2;
  int i = 0;
  if (x & 1 && n > 0) {
    PIXEL;
    i++;
  } /* the vectors start at an even column */
  const v128_t o = wasm_i16x8_splat(off), h = wasm_i16x8_splat(128), a = wasm_i8x16_splat(-1),
               kr = wasm_i32x4_splat((rv << 16) | (ky & 0xffff)),
               kb = wasm_i32x4_splat((bu << 16) | (ky & 0xffff)),
               kg = wasm_i32x4_splat((int)((unsigned)-gu << 16) | (ky & 0xffff)),
               kv = wasm_i32x4_splat(-gv & 0xffff), z = wasm_i32x4_splat(0);
  for (; i + 16 <= n; i += 16) {
    int s = x + i;
    v128_t y = wasm_v128_load(Y + s), u8 = wasm_i16x8_sub(wasm_u16x8_load8x8(U + (s >> 1)), h),
           v8 = wasm_i16x8_sub(wasm_u16x8_load8x8(V + (s >> 1)), h), c3[3][4];
    for (int j = 0; j < 2; j++) {
      v128_t l = wasm_i16x8_sub(j ? wasm_u16x8_extend_high_u8x16(y) : wasm_u16x8_extend_low_u8x16(y), o),
             u = j ? wasm_i16x8_shuffle(u8, u8, 4, 4, 5, 5, 6, 6, 7, 7)
                   : wasm_i16x8_shuffle(u8, u8, 0, 0, 1, 1, 2, 2, 3, 3),
             v = j ? wasm_i16x8_shuffle(v8, v8, 4, 4, 5, 5, 6, 6, 7, 7)
                   : wasm_i16x8_shuffle(v8, v8, 0, 0, 1, 1, 2, 2, 3, 3);
#define LO(p, q) wasm_i16x8_shuffle(p, q, 0, 8, 1, 9, 2, 10, 3, 11)
#define HI(p, q) wasm_i16x8_shuffle(p, q, 4, 12, 5, 13, 6, 14, 7, 15)
#define DOT wasm_i32x4_dot_i16x8
#define SH(p) wasm_i32x4_shr(p, 7)
      c3[0][2 * j] = SH(DOT(LO(l, v), kr));
      c3[0][2 * j + 1] = SH(DOT(HI(l, v), kr));
      c3[1][2 * j] = SH(wasm_i32x4_add(DOT(LO(l, u), kg), DOT(LO(v, z), kv)));
      c3[1][2 * j + 1] = SH(wasm_i32x4_add(DOT(HI(l, u), kg), DOT(HI(v, z), kv)));
      c3[2][2 * j] = SH(DOT(LO(l, u), kb));
      c3[2][2 * j + 1] = SH(DOT(HI(l, u), kb));
    }
    v128_t ch[3];
    for (int k = 0; k < 3; k++) {
      ch[k] = wasm_u8x16_narrow_i16x8(wasm_i16x8_narrow_i32x4(c3[k][0], c3[k][1]),
                                      wasm_i16x8_narrow_i32x4(c3[k][2], c3[k][3]));
    }
    v128_t bg = wasm_i8x16_shuffle(ch[2], ch[1], 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23),
           ra = wasm_i8x16_shuffle(ch[0], a, 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23),
           bh = wasm_i8x16_shuffle(ch[2], ch[1], 8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, 15,
                                   31),
           rh = wasm_i8x16_shuffle(ch[0], a, 8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, 15, 31);
    wasm_v128_store(out + i, LO(bg, ra));
    wasm_v128_store(out + i + 4, HI(bg, ra));
    wasm_v128_store(out + i + 8, LO(bh, rh));
    wasm_v128_store(out + i + 12, HI(bh, rh));
  }
  for (; i < n; i++) {
    PIXEL;
  }
}

/* AIR's own conversion: three ten-bit sums in a word, clamped one by one */
static uint32_t table_pixel(const conv *c, int y, int u, int v) {
  uint32_t s = c->y[y] + c->v[v] + c->u[u] - 0x80200800u;
  if (s & 0x40100400u) {
    if (s & 0x400) {
      s = s & 0x800 ? (s & ~0x3ffu) + 0x400 : s | 0x3ff;
    }
    if (s & 0x100000) {
      s = s & 0x200000 ? (s & 0xfff003ffu) + 0x100000 : s | 0xffc00;
    }
    if (s & 0x40000000) {
      s = s >> 31 ? (s & 0xc00fffffu) + 0x40000000 : (s & 0xfffff) | 0x3ff00000;
    }
  }
  return 0xff000000u | (s >> 6 & 0xff0000) | (s >> 4 & 0xff00) | (s >> 2 & 0xff);
}

static void row(const conv *c, int w, const uint8_t *Y, const uint8_t *U, const uint8_t *V, uint32_t *out,
                int x, int n) {
  int m = x + n >= w && x < w ? w - 1 - x : n;
  simd_run(c, Y, U, V, out, x, m);
  for (; m < n; m++) {
    out[m] = table_pixel(c, Y[x + m], U[(x + m) >> 1], V[(x + m) >> 1]);
  }
}

void _Z22ConvertYUV12ToRGBASpanP16ColorConverter_tiiiiPKhS2_S2_Pjill(const conv *c, int w, int h, int ys,
                                                                     int uvs, const uint8_t *Y,
                                                                     const uint8_t *U, const uint8_t *V,
                                                                     uint32_t *out, int n, int x, int y) {
  y >>= 16;
  row(c, w, Y + y * ys, U + y / 2 * uvs, V + y / 2 * uvs, out, x >> 16, n);
}

void _Z18ConvertYUV12ToBGRAP16ColorConverter_tiiiiPKhS2_S2_P9SMImage_tl(const conv *c, int w, int h, int ys,
                                                                        int uvs, const uint8_t *Y,
                                                                        const uint8_t *U, const uint8_t *V,
                                                                        const image *m, int unused) {
  for (int y = 0; y < h; y++) {
    simd_run(c, Y + y * ys, U + y / 2 * uvs, V + y / 2 * uvs,
             (uint32_t *)(m->bits + (m->flipped ? h - 1 - y : y) * m->rowbytes), 0, w);
  }
}

/* The half-size picture of a 32 bit one (a mipmap level, for video drawn smaller than it is): each byte the
 * mean of 2 x 2, rounded down, as AIR's own loop has it, which goes byte by byte. SRECT {xmin, xmax, ymin,
 * ymax} counts in the small picture; the output starts at `out` */
void air_orig_MipMapHelper(const uint8_t *in, int stride, int type, uint8_t *out, int outStride,
                           const int32_t *r, const void *colors);

void _Z12MipMapHelperPKhi11EBitmapTypePhiRK5SRECTP11SColorTable(const uint8_t *in, int stride, int type,
                                                                uint8_t *out, int outStride, const int32_t *r,
                                                                const void *colors) {
  if (type != 5) {
    air_orig_MipMapHelper(in, stride, type, out, outStride, r, colors);
    return;
  }
  int w = r[1] - r[0];
  for (int y = r[2]; y < r[3]; y++, out += outStride / 4 * 4) {
    const uint8_t *a = in + 2 * y * stride + 8 * r[0], *b = a + stride;
    int x = 0;
    for (; x + 4 <= w; x += 4) {
      v128_t s[2];
      for (int j = 0; j < 2; j++) {
        v128_t p = wasm_v128_load(a + 8 * x + 16 * j), q = wasm_v128_load(b + 8 * x + 16 * j);
        v128_t l = wasm_i16x8_add(wasm_u16x8_extend_low_u8x16(p), wasm_u16x8_extend_low_u8x16(q)),
               h = wasm_i16x8_add(wasm_u16x8_extend_high_u8x16(p), wasm_u16x8_extend_high_u8x16(q));
        s[j] = wasm_u16x8_shr(wasm_i16x8_add(wasm_i64x2_shuffle(l, h, 0, 2), wasm_i64x2_shuffle(l, h, 1, 3)),
                              2);
      }
      wasm_v128_store(out + 4 * x, wasm_u8x16_narrow_i16x8(s[0], s[1]));
    }
    for (; x < w; x++) {
      for (int c = 0; c < 4; c++) {
        out[4 * x + c] = (a[8 * x + c] + a[8 * x + 4 + c] + b[8 * x + c] + b[8 * x + 4 + c]) >> 2;
      }
    }
  }
}

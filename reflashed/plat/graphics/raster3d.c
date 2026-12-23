// 3D display objects: the perspective bitmap blit (CRaster::Blt32Perspective) for the case movies use most,
// smooth (bilinear) and not repeated, four pixels at a time in wasm SIMD128 (Session 76). raster.bc's own
// function, renamed air_orig_Blt32Perspective by reflashed/retarget/ir-patches.txt, still does the other
// cases. What it computes, as the original's C path:
//   per pixel u = rint(x / w), v = rint(y / w) (16.16 source coordinates), clamped to [0, umax] and [0,
//   vmax]; the 2 x 2 source pixels at (u >> 16, v >> 16) mixed by the fractions fx = (u >> 8) & 255, fy = (v
//   >> 8) & 255: top = p00 * (256 - fx) + p01 * fx, bottom likewise one row down, out = (top * (256 - fy) +
//   bottom * fy) >> 16 (each channel, into 16-bit RGBI); the blit stops at the first pixel whose next source
//   row is not before `end` (after it, for a negative stride); x, y, w step by dx, dy, dw and are stored
// back. The original steps x, y, w one float add a pixel; here four lanes step by 4 dx (a rounding difference
// far below a source pixel: the coordinates are 16.16 fixed point). Two pixels whose source pixels are all
// transparent (0) give 0 without the arithmetic: 3D objects' bitmaps are often mostly empty. The C path ran
// at about 11 ns a pixel, the NEON path as SIMD128 at about 5.5 and this one at about 3 (less on empty
// source).
#include <wasm_simd128.h>
#include "../../air-names.h"

// PerspectiveStepperLocal (armv7)
typedef struct {
  float x, y, w, pad, dx, dy, dw, pad2;
  int umax, vmax;
} Stepper;

void air_orig_Blt32Perspective(Stepper *st, const unsigned char *src, int stride, unsigned n, void *dst,
                               _Bool smooth, _Bool repeat, const unsigned char *end);

static inline v128_t pair(const unsigned char *pa, const unsigned char *pb) {
  return wasm_v128_load64_lane(pb, wasm_v128_load64_zero(pa), 1);
}

// one pixel pair: rows r0 = [a00 a01 b00 b01], r1 = [a10 a11 b10 b11] (bytes); wx/wy: [256-f x4, f x4] for a
// and b
static inline v128_t mix2(v128_t r0, v128_t r1, v128_t wxa, v128_t wxb, v128_t wya, v128_t wyb) {
  v128_t a0 = wasm_i16x8_mul(wasm_u16x8_extend_low_u8x16(r0), wxa),
         b0 = wasm_i16x8_mul(wasm_u16x8_extend_high_u8x16(r0), wxb);
  v128_t a1 = wasm_i16x8_mul(wasm_u16x8_extend_low_u8x16(r1), wxa),
         b1 = wasm_i16x8_mul(wasm_u16x8_extend_high_u8x16(r1), wxb);
  // [topA, botA]
  v128_t ta = wasm_i16x8_add(wasm_i16x8_shuffle(a0, a1, 0, 1, 2, 3, 8, 9, 10, 11),
                             wasm_i16x8_shuffle(a0, a1, 4, 5, 6, 7, 12, 13, 14, 15));
  v128_t tb = wasm_i16x8_add(wasm_i16x8_shuffle(b0, b1, 0, 1, 2, 3, 8, 9, 10, 11),
                             wasm_i16x8_shuffle(b0, b1, 4, 5, 6, 7, 12, 13, 14, 15));
  v128_t ra = wasm_u32x4_shr(
      wasm_i32x4_add(wasm_u32x4_extmul_low_u16x8(ta, wya), wasm_u32x4_extmul_high_u16x8(ta, wya)), 16);
  v128_t rb = wasm_u32x4_shr(
      wasm_i32x4_add(wasm_u32x4_extmul_low_u16x8(tb, wyb), wasm_u32x4_extmul_high_u16x8(tb, wyb)), 16);
  return wasm_u16x8_narrow_i32x4(ra, rb);
}

void CRaster_Blt32Perspective(Stepper *st, const unsigned char *src, int stride, unsigned n, void *dst,
                              _Bool smooth, _Bool repeat, const unsigned char *end) {
  if (!smooth || repeat) {
    air_orig_Blt32Perspective(st, src, stride, n, dst, smooth, repeat, end);
    return;
  }
  const float dx = st->dx, dy = st->dy, dw = st->dw;
  v128_t X = wasm_f32x4_make(st->x, st->x + dx, st->x + 2 * dx, st->x + 3 * dx),
         DX = wasm_f32x4_splat(4 * dx);
  v128_t Y = wasm_f32x4_make(st->y, st->y + dy, st->y + 2 * dy, st->y + 3 * dy),
         DY = wasm_f32x4_splat(4 * dy);
  v128_t W = wasm_f32x4_make(st->w, st->w + dw, st->w + 2 * dw, st->w + 3 * dw),
         DW = wasm_f32x4_splat(4 * dw);
  const v128_t umax = wasm_i32x4_splat(st->umax), vmax = wasm_i32x4_splat(st->vmax),
               zero = wasm_i32x4_splat(0), one = wasm_f32x4_splat(1.0f);
  const v128_t m255 = wasm_i32x4_splat(255), k256 = wasm_i32x4_splat(256), S = wasm_i32x4_splat(stride),
               m4 = wasm_i32x4_splat(-4);
  unsigned char *out = dst;
  unsigned done = 0;
  while (done < n) {
    v128_t inv = wasm_f32x4_div(one, W);
    v128_t U = wasm_i32x4_trunc_sat_f32x4(wasm_f32x4_nearest(wasm_f32x4_mul(X, inv)));
    v128_t V = wasm_i32x4_trunc_sat_f32x4(wasm_f32x4_nearest(wasm_f32x4_mul(Y, inv)));
    U = wasm_i32x4_max(wasm_i32x4_min(U, umax), zero);
    V = wasm_i32x4_max(wasm_i32x4_min(V, vmax), zero);
    v128_t OFF = wasm_i32x4_add(wasm_i32x4_mul(wasm_i32x4_shr(V, 16), S),
                                wasm_v128_and(wasm_i32x4_shr(U, 14), m4));
    const unsigned char *p0 = src + wasm_i32x4_extract_lane(OFF, 0),
                        *p1 = src + wasm_i32x4_extract_lane(OFF, 1);
    const unsigned char *p2 = src + wasm_i32x4_extract_lane(OFF, 2),
                        *p3 = src + wasm_i32x4_extract_lane(OFF, 3);
    v128_t F = wasm_v128_and(wasm_u32x4_shr(U, 8), m255), G = wasm_i32x4_sub(k256, F);  // fx, 256 - fx
    v128_t FY = wasm_v128_and(wasm_u32x4_shr(V, 8), m255), GY = wasm_i32x4_sub(k256, FY);
    const unsigned char *pp[4] = {p0, p1, p2, p3};
    unsigned k = n - done < 4 ? n - done : 4, ok = k;
    for (unsigned i = 0; i < k; i++) {
      const unsigned char *q = pp[i] + stride;
      if (stride > 0 ? !(q < end) : !(q > end)) {
        ok = i;
        break;
      }
    }
    // the last pixels, or the source ends: one by one, then x, y, w of the next pixel (lane ok) go back
    if (ok < 4) {
      int fx[4], gx[4], fy[4], gy[4];
      wasm_v128_store(fx, F);
      wasm_v128_store(gx, G);
      wasm_v128_store(fy, FY);
      wasm_v128_store(gy, GY);
      for (unsigned i = 0; i < ok; i++, out += 8) {
        v128_t wx = wasm_i16x8_make(gx[i], gx[i], gx[i], gx[i], fx[i], fx[i], fx[i], fx[i]),
               wy = wasm_i16x8_make(gy[i], gy[i], gy[i], gy[i], fy[i], fy[i], fy[i], fy[i]);
        wasm_v128_store64_lane(
            out, mix2(pair(pp[i], pp[i]), pair(pp[i] + stride, pp[i] + stride), wx, wx, wy, wy), 0);
      }
      float xs[4], ys[4], ws[4];
      wasm_v128_store(xs, X);
      wasm_v128_store(ys, Y);
      wasm_v128_store(ws, W);
      st->x = xs[ok];
      st->y = ys[ok];
      st->w = ws[ok];
      return;
    }
    v128_t r0 = pair(p0, p1), r1 = pair(p0 + stride, p1 + stride), r2 = pair(p2, p3),
           r3 = pair(p2 + stride, p3 + stride);
    v128_t o01 = zero, o23 = zero;
    if (wasm_v128_any_true(wasm_v128_or(r0, r1))) {
      o01 = mix2(r0, r1, wasm_i16x8_shuffle(G, F, 0, 0, 0, 0, 8, 8, 8, 8),
                 wasm_i16x8_shuffle(G, F, 2, 2, 2, 2, 10, 10, 10, 10),
                 wasm_i16x8_shuffle(GY, FY, 0, 0, 0, 0, 8, 8, 8, 8),
                 wasm_i16x8_shuffle(GY, FY, 2, 2, 2, 2, 10, 10, 10, 10));
    }
    if (wasm_v128_any_true(wasm_v128_or(r2, r3))) {
      o23 = mix2(r2, r3, wasm_i16x8_shuffle(G, F, 4, 4, 4, 4, 12, 12, 12, 12),
                 wasm_i16x8_shuffle(G, F, 6, 6, 6, 6, 14, 14, 14, 14),
                 wasm_i16x8_shuffle(GY, FY, 4, 4, 4, 4, 12, 12, 12, 12),
                 wasm_i16x8_shuffle(GY, FY, 6, 6, 6, 6, 14, 14, 14, 14));
    }
    wasm_v128_store(out, o01);
    wasm_v128_store(out + 16, o23);
    out += 32;
    done += 4;
    X = wasm_f32x4_add(X, DX);
    Y = wasm_f32x4_add(Y, DY);
    W = wasm_f32x4_add(W, DW);
  }
  st->x = wasm_f32x4_extract_lane(X, 0);
  st->y = wasm_f32x4_extract_lane(Y, 0);
  st->w = wasm_f32x4_extract_lane(W, 0);
}

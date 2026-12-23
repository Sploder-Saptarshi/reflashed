/* JPEG colours. Flash Player for Windows converts YCbCr to RGB eight pixels at a time with MMX, which rounds
   each product down, and the last few of a row with the C code's tables, which round to the nearest; AIR for
   iOS uses those tables for all (reflashed/retarget/ir-patches.txt puts this in place of jdcolor's
   ycc_rgb_convert). Compared with Adobe's projector (docs/NOTES.md, Session 83): R = Y + floor(1.402 Cr), G =
   Y - floor(0.34414 Cb) - floor(0.71414 Cr), B = Y + floor(1.772 Cb), then clamped. */
#include <stdint.h>
#include <wasm_simd128.h>
typedef uint8_t u8;

static u8 clamp(int v) {
  return v < 0 ? 0 : v > 255 ? 255 : v;
}

static v128_t mul(v128_t c, int16_t lo14) { /* floor(c * lo14 / 2^13), c in -128..127 */
  v128_t k = wasm_i16x8_splat(lo14), l = wasm_i32x4_shr(wasm_i32x4_extmul_low_i16x8(c, k), 13),
         h = wasm_i32x4_shr(wasm_i32x4_extmul_high_i16x8(c, k), 13);
  return wasm_i16x8_narrow_i32x4(l, h);
}

void reflashed_ycc_rgb_convert(void *cinfo, u8 ***in, unsigned row, u8 **out, int rows) {
  int w = ((int *)cinfo)[25] /* output_width */;
  for (; rows > 0; rows--, row++) {
    const u8 *y = in[0][row], *b = in[1][row], *r = in[2][row];
    u8 *o = *out++;
    int x = 0;
    const v128_t bias = wasm_i16x8_splat(128), full = wasm_i8x16_splat(-1);
    for (; x + 8 <= w; x += 8) {
      v128_t Y = wasm_u16x8_load8x8(y + x), cb = wasm_i16x8_sub(wasm_u16x8_load8x8(b + x), bias),
             cr = wasm_i16x8_sub(wasm_u16x8_load8x8(r + x), bias);
      v128_t R = wasm_i16x8_add(Y, mul(cr, 11485)), B = wasm_i16x8_add(Y, mul(cb, 14516));
      v128_t G = wasm_i16x8_sub(wasm_i16x8_sub(Y, mul(cb, 2819)), mul(cr, 5850));
      v128_t bg = wasm_u8x16_narrow_i16x8(B, G),
             ra = wasm_i8x16_shuffle(wasm_u8x16_narrow_i16x8(R, R), full, 0, 1, 2, 3, 4, 5, 6, 7, 16, 17, 18,
                                     19, 20, 21, 22, 23);
      v128_t BG = wasm_i8x16_shuffle(bg, bg, 0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15),
             RA = wasm_i8x16_shuffle(ra, ra, 0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15);
      wasm_v128_store(o + x * 4, wasm_i16x8_shuffle(BG, RA, 0, 8, 1, 9, 2, 10, 3, 11));
      wasm_v128_store(o + x * 4 + 16, wasm_i16x8_shuffle(BG, RA, 4, 12, 5, 13, 6, 14, 7, 15));
    }
    for (; x < w; x++) {
      int Y = y[x], cb = b[x] - 128, cr = r[x] - 128;
      o[x * 4] = clamp(Y + ((116130 * cb + 32768) >> 16));
      o[x * 4 + 1] = clamp(Y + ((-22554 * cb - 46802 * cr + 32768) >> 16));
      o[x * 4 + 2] = clamp(Y + ((91881 * cr + 32768) >> 16));
      o[x * 4 + 3] = 255;
    }
  }
}

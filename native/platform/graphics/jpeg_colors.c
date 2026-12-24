// JPEG colours. Flash Player for Windows converts YCbCr to RGB eight pixels at a time with MMX, which rounds
// each product down, and the last few of a row with the C code's tables, which round to the nearest; AIR for
// iOS uses those tables for all (native/retarget/ir-patches.txt puts this in place of jdcolor's
// ycc_rgb_convert). Compared with Adobe's projector: R = Y + floor(1.402 Cr), G = Y - floor(0.34414 Cb) -
// floor(0.71414 Cr), B = Y + floor(1.772 Cb), then clamped.
#include <stdint.h>
#include <wasm_simd128.h>
#include "../fields.h"

#define DECOMPRESS_OUTPUT_WIDTH 100  // libjpeg's jpeg_decompress_struct

static uint8_t clamp(int value) {
  return value < 0 ? 0 : value > 255 ? 255 : value;
}

// The factors in 65536ths, rounded to the nearest
static void convert_pixel(int y, int cb, int cr, uint8_t *output) {
  const int half = 32768;
  output[0] = clamp(y + ((116130 * cb + half) >> 16));
  output[1] = clamp(y + ((-22554 * cb - 46802 * cr + half) >> 16));
  output[2] = clamp(y + ((91881 * cr + half) >> 16));
  output[3] = 255;
}

// floor(chroma * factor / 8192), of chroma from -128 to 127
static v128_t multiply(v128_t chroma, int16_t factor) {
  v128_t factors = wasm_i16x8_splat(factor);
  v128_t first = wasm_i32x4_shr(wasm_i32x4_extmul_low_i16x8(chroma, factors), 13);
  v128_t second = wasm_i32x4_shr(wasm_i32x4_extmul_high_i16x8(chroma, factors), 13);
  return wasm_i16x8_narrow_i32x4(first, second);
}

static v128_t load_chroma(const uint8_t *from) {
  return wasm_i16x8_sub(wasm_u16x8_load8x8(from), wasm_i16x8_const_splat(128));
}

// a0 b0 a1 b1 ... of two vectors' eight numbers, as bytes
static v128_t interleave_bytes(v128_t a, v128_t b) {
  v128_t bytes = wasm_u8x16_narrow_i16x8(a, b);
  return wasm_i8x16_shuffle(bytes, bytes, 0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15);
}

static void convert_eight(const uint8_t *luma, const uint8_t *chroma_blue, const uint8_t *chroma_red,
                          uint8_t *output) {
  v128_t y = wasm_u16x8_load8x8(luma), cb = load_chroma(chroma_blue), cr = load_chroma(chroma_red);
  v128_t red = wasm_i16x8_add(y, multiply(cr, 11485));
  v128_t green = wasm_i16x8_sub(wasm_i16x8_sub(y, multiply(cb, 2819)), multiply(cr, 5850));
  v128_t blue = wasm_i16x8_add(y, multiply(cb, 14516));
  v128_t blue_green = interleave_bytes(blue, green);
  v128_t red_alpha = interleave_bytes(red, wasm_i16x8_const_splat(255));
  wasm_v128_store(output, wasm_i16x8_shuffle(blue_green, red_alpha, 0, 8, 1, 9, 2, 10, 3, 11));
  wasm_v128_store(output + 16, wasm_i16x8_shuffle(blue_green, red_alpha, 4, 12, 5, 13, 6, 14, 7, 15));
}

void reflashed_ycc_rgb_convert(void *decompress, uint8_t ***planes, unsigned row, uint8_t **outputs,
                               int rows) {
  int width = FIELD(decompress, DECOMPRESS_OUTPUT_WIDTH, int);
  for (; rows > 0; rows--, row++, outputs++) {
    const uint8_t *y = planes[0][row], *cb = planes[1][row], *cr = planes[2][row];
    int x = 0;
    for (; x + 8 <= width; x += 8) {
      convert_eight(y + x, cb + x, cr + x, *outputs + 4 * x);
    }
    for (; x < width; x++) {
      convert_pixel(y[x], cb[x] - 128, cr[x] - 128, *outputs + 4 * x);
    }
  }
}

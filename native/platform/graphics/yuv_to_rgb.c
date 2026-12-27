// The YUV to RGB conversion of video drawn by the software rasteriser, as desktop Flash Player's. AIR for iOS
// converts with lookup tables; desktop Flash uses SIMD with the coefficients its ColorConverter_t still
// carries here, and the tables only for a picture's last column, drawn straight from the decoder (whole
// pictures, of streams, have none). The two differ by up to 2/255.
#include <stdint.h>
#include <wasm_simd128.h>
#include "../../air_names.h"

typedef struct {  // ColorConverter_t
  uint32_t y_table[256], v_table[256], u_table[256];
  int32_t luma_offset, luma;  // luma: in 128ths; the others in 64ths
  int32_t v_to_red, u_to_blue, v_to_green, u_to_green;
  int32_t one;  // 128
  int32_t space;
  uint8_t is_full_range;
} Converter;

typedef struct {  // SMImage_t
  int32_t id, width, height, is_flipped, stride;
  uint8_t *bits;
} Image;

typedef struct {
  const uint8_t *restrict y, *restrict u, *restrict v;
} Row;

// ---- Desktop Flash's

typedef struct {  // in 128ths
  int luma_offset, luma, v_to_red, u_to_blue, v_to_green, u_to_green;
} Coefficients;

static inline Coefficients coefficients_of(const Converter *converter) {
  return (Coefficients){
      .luma_offset = converter->luma_offset,
      .luma = converter->luma + converter->is_full_range,  // the desktop's: 129/128 rather than 1
      .v_to_red = converter->v_to_red * 2,
      .u_to_blue = converter->u_to_blue * 2,
      .v_to_green = converter->v_to_green * 2,
      .u_to_green = converter->u_to_green * 2,
  };
}

static inline int to_byte(int in_128ths) {
  int value = in_128ths >> 7;
  return value < 0 ? 0 : value > 255 ? 255 : value;
}

static inline uint32_t convert_pixel(const Coefficients *by, Row row, int x) {
  int luma = (row.y[x] - by->luma_offset) * by->luma;
  int u = row.u[x >> 1] - 128, v = row.v[x >> 1] - 128;
  int red = to_byte(luma + by->v_to_red * v);
  int green = to_byte(luma - by->u_to_green * u - by->v_to_green * v);
  int blue = to_byte(luma + by->u_to_blue * u);
  return 0xff000000u | red << 16 | green << 8 | blue;
}

#define FIRST_HALVES_16(a, b) wasm_i16x8_shuffle(a, b, 0, 8, 1, 9, 2, 10, 3, 11)
#define SECOND_HALVES_16(a, b) wasm_i16x8_shuffle(a, b, 4, 12, 5, 13, 6, 14, 7, 15)
#define FIRST_HALVES_8(a, b) wasm_i8x16_shuffle(a, b, 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23)
#define SECOND_HALVES_8(a, b) \
  wasm_i8x16_shuffle(a, b, 8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, 15, 31)

// Two factors for wasm_i32x4_dot_i16x8
static inline v128_t factors(int first, int second) {
  return wasm_i32x4_splat((int)((unsigned)second << 16 | (first & 0xffff)));
}

// (a * the first factor + b * the second) / 128, of eight
static inline v128_t weigh(v128_t a, v128_t b, v128_t by) {
  v128_t first = wasm_i32x4_dot_i16x8(FIRST_HALVES_16(a, b), by);
  v128_t second = wasm_i32x4_dot_i16x8(SECOND_HALVES_16(a, b), by);
  return wasm_i16x8_narrow_i32x4(wasm_i32x4_shr(first, 7), wasm_i32x4_shr(second, 7));
}

// The same with c and a factor of its own
static inline v128_t weigh_three(v128_t a, v128_t b, v128_t by, v128_t c, v128_t by_c) {
  const v128_t zero = wasm_i32x4_const_splat(0);
  v128_t first = wasm_i32x4_add(wasm_i32x4_dot_i16x8(FIRST_HALVES_16(a, b), by),
                                wasm_i32x4_dot_i16x8(FIRST_HALVES_16(c, zero), by_c));
  v128_t second = wasm_i32x4_add(wasm_i32x4_dot_i16x8(SECOND_HALVES_16(a, b), by),
                                 wasm_i32x4_dot_i16x8(SECOND_HALVES_16(c, zero), by_c));
  return wasm_i16x8_narrow_i32x4(wasm_i32x4_shr(first, 7), wasm_i32x4_shr(second, 7));
}

static inline v128_t load_chroma(const uint8_t *from) {
  return wasm_i16x8_sub(wasm_u16x8_load8x8(from), wasm_i16x8_const_splat(128));
}

// `count` pixels from column x on
static void convert_span(const Converter *converter, Row row, int x, int count, uint32_t *restrict output) {
  const Coefficients by = coefficients_of(converter);
  int i = 0;
  if (x & 1 && count > 0) {  // the vectors start at an even column
    output[i++] = convert_pixel(&by, row, x);
  }
  const v128_t luma_offset = wasm_i16x8_splat(by.luma_offset), opaque = wasm_i8x16_const_splat(-1);
  const v128_t to_red = factors(by.luma, by.v_to_red), to_blue = factors(by.luma, by.u_to_blue);
  const v128_t to_green = factors(by.luma, -by.u_to_green), v_to_green = factors(-by.v_to_green, 0);
  for (; i + 16 <= count; i += 16) {
    v128_t y = wasm_v128_load(row.y + x + i);
    v128_t u = load_chroma(row.u + ((x + i) >> 1)), v = load_chroma(row.v + ((x + i) >> 1));

    v128_t y1 = wasm_i16x8_sub(wasm_u16x8_extend_low_u8x16(y), luma_offset);
    v128_t y2 = wasm_i16x8_sub(wasm_u16x8_extend_high_u8x16(y), luma_offset);
    v128_t u1 = FIRST_HALVES_16(u, u), u2 = SECOND_HALVES_16(u, u);
    v128_t v1 = FIRST_HALVES_16(v, v), v2 = SECOND_HALVES_16(v, v);

    v128_t red = wasm_u8x16_narrow_i16x8(weigh(y1, v1, to_red), weigh(y2, v2, to_red));
    v128_t green = wasm_u8x16_narrow_i16x8(weigh_three(y1, u1, to_green, v1, v_to_green),
                                           weigh_three(y2, u2, to_green, v2, v_to_green));
    v128_t blue = wasm_u8x16_narrow_i16x8(weigh(y1, u1, to_blue), weigh(y2, u2, to_blue));

    v128_t blue_green = FIRST_HALVES_8(blue, green), red_alpha = FIRST_HALVES_8(red, opaque);
    wasm_v128_store(output + i, FIRST_HALVES_16(blue_green, red_alpha));
    wasm_v128_store(output + i + 4, SECOND_HALVES_16(blue_green, red_alpha));
    blue_green = SECOND_HALVES_8(blue, green);
    red_alpha = SECOND_HALVES_8(red, opaque);
    wasm_v128_store(output + i + 8, FIRST_HALVES_16(blue_green, red_alpha));
    wasm_v128_store(output + i + 12, SECOND_HALVES_16(blue_green, red_alpha));
  }
  for (; i < count; i++) {
    output[i] = convert_pixel(&by, row, x + i);
  }
}

// ---- AIR's: three ten-bit sums in a word, clamped one by one. Above each is a bit for what doesn't fit, and
// one more for its sign

static uint32_t convert_pixel_with_tables(const Converter *converter, Row row, int x) {
  uint32_t sums = converter->y_table[row.y[x]] + converter->v_table[row.v[x >> 1]] +
                  converter->u_table[row.u[x >> 1]] - 0x80200800u;
  if (sums & 0x40100400u) {
    if (sums & 0x400) {
      sums = sums & 0x800 ? (sums & ~0x3ffu) + 0x400 : sums | 0x3ff;
    }
    if (sums & 0x100000) {
      sums = sums & 0x200000 ? (sums & 0xfff003ffu) + 0x100000 : sums | 0xffc00;
    }
    if (sums & 0x40000000) {
      sums = sums >> 31 ? (sums & 0xc00fffffu) + 0x40000000 : (sums & 0xfffff) | 0x3ff00000;
    }
  }
  return 0xff000000u | (sums >> 6 & 0xff0000) | (sums >> 4 & 0xff00) | (sums >> 2 & 0xff);
}

// ---- What AIR calls

static inline Row row_at(const uint8_t *y_plane, const uint8_t *u_plane, const uint8_t *v_plane, int y_stride,
                         int uv_stride, int y) {
  return (Row){y_plane + y * y_stride, u_plane + y / 2 * uv_stride, v_plane + y / 2 * uv_stride};
}

// x and y: 16.16
void ConvertYUV12ToRGBASpan(const Converter *converter, int width, int height, int y_stride, int uv_stride,
                            const uint8_t *y_plane, const uint8_t *u_plane, const uint8_t *v_plane,
                            uint32_t *output, int count, int x, int y) {
  (void)height;
  Row row = row_at(y_plane, u_plane, v_plane, y_stride, uv_stride, y >> 16);
  x >>= 16;
  int last = width - 1;
  int before_last = x <= last && x + count > last ? last - x : count;
  convert_span(converter, row, x, before_last, output);
  for (int i = before_last; i < count; i++) {
    output[i] = convert_pixel_with_tables(converter, row, x + i);
  }
}

void ConvertYUV12ToBGRA(const Converter *converter, int width, int height, int y_stride, int uv_stride,
                        const uint8_t *y_plane, const uint8_t *u_plane, const uint8_t *v_plane,
                        const Image *image, int unused) {
  (void)unused;
  for (int y = 0; y < height; y++) {
    int to = image->is_flipped ? height - 1 - y : y;
    convert_span(converter, row_at(y_plane, u_plane, v_plane, y_stride, uv_stride, y), 0, width,
                 (uint32_t *)(image->bits + to * image->stride));
  }
}

// ---- The half-size picture of another (a mipmap level, for video drawn smaller than it is): each byte the
// mean of 2 x 2, rounded down, as AIR's own loop has it, which goes byte by byte

enum { BITMAP_32_BIT = 5 };

typedef struct {
  int32_t left, right, top, bottom;
} SRect;

void air_orig_MipMapHelper(const uint8_t *input, int stride, int type, uint8_t *output, int output_stride,
                           const SRect *area, const void *colors);

// Two pixels of 16 bits a channel, from four of each of two rows
static inline v128_t mean_of_squares(const uint8_t *row, const uint8_t *next_row) {
  v128_t a = wasm_v128_load(row), b = wasm_v128_load(next_row);
  v128_t left = wasm_i16x8_add(wasm_u16x8_extend_low_u8x16(a), wasm_u16x8_extend_low_u8x16(b));
  v128_t right = wasm_i16x8_add(wasm_u16x8_extend_high_u8x16(a), wasm_u16x8_extend_high_u8x16(b));
  v128_t sum = wasm_i16x8_add(wasm_i64x2_shuffle(left, right, 0, 2), wasm_i64x2_shuffle(left, right, 1, 3));
  return wasm_u16x8_shr(sum, 2);
}

// The area counts in the small picture; `output` is its top left
void MipMapHelper(const uint8_t *input, int stride, int type, uint8_t *output, int output_stride,
                  const SRect *area, const void *colors) {
  if (type != BITMAP_32_BIT) {
    air_orig_MipMapHelper(input, stride, type, output, output_stride, area, colors);
    return;
  }
  int width = area->right - area->left;
  for (int y = area->top; y < area->bottom; y++) {
    const uint8_t *row = input + 2 * y * stride + 8 * area->left, *next_row = row + stride;
    int x = 0;
    for (; x + 4 <= width; x += 4) {
      v128_t first = mean_of_squares(row + 8 * x, next_row + 8 * x);
      v128_t second = mean_of_squares(row + 8 * x + 16, next_row + 8 * x + 16);
      wasm_v128_store(output + 4 * x, wasm_u8x16_narrow_i16x8(first, second));
    }
    for (; x < width; x++) {
      for (int i = 8 * x; i < 8 * x + 4; i++) {
        output[i - 4 * x] = (row[i] + row[i + 4] + next_row[i] + next_row[i + 4]) >> 2;
      }
    }
    output += output_stride / 4 * 4;
  }
}

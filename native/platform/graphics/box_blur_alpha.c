// The box blur pass on one channel, sixteen rows at a time (box_blur.h): the alpha that drop shadows, glows
// and bevels blur.
#include "../threads/helpers.h"
#include "box_blur_strip.h"

enum { ROWS = 16 };

static inline void interleave(const v128_t *from, v128_t *to) {
  for (int i = 0; i < ROWS / 2; i++) {
    v128_t a = from[i], b = from[i + ROWS / 2];
    to[2 * i] = wasm_i8x16_shuffle(a, b, 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23);
    to[2 * i + 1] = wasm_i8x16_shuffle(a, b, 8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, 15, 31);
  }
}

static inline void transpose(v128_t *block) {
  v128_t other[ROWS];
  interleave(block, other);
  interleave(other, block);
  interleave(block, other);
  interleave(other, block);
}

// The columns of up to 16 rows; those that are missing repeat the first. False: all 0
static _Bool read_strip(const uint8_t *source, int stride, int rows, uint32_t width, v128_t *columns) {
  const uint8_t *row[ROWS];
  for (int y = 0; y < ROWS; y++) {
    row[y] = source + (size_t)(y < rows ? y : 0) * stride;
  }
  v128_t seen = wasm_i32x4_const_splat(0);
  uint32_t x = 0;
  for (; x + ROWS <= width; x += ROWS) {
    v128_t seen_here = wasm_i32x4_const_splat(0);
    for (int y = 0; y < ROWS; y++) {
      columns[x + y] = wasm_v128_load(row[y] + x);
      seen_here = wasm_v128_or(seen_here, columns[x + y]);
    }
    if (wasm_v128_any_true(seen_here)) {
      transpose(columns + x);
      seen = wasm_v128_or(seen, seen_here);
    }
  }
  for (; x < width; x++) {
    uint8_t column[ROWS];
    for (int y = 0; y < ROWS; y++) {
      column[y] = row[y][x];
    }
    columns[x] = wasm_v128_load(column);
    seen = wasm_v128_or(seen, columns[x]);
  }
  return wasm_v128_any_true(seen);
}

typedef struct {
  const uint8_t *source;
  int source_stride;
  uint8_t *output;
  int output_stride;
  uint32_t width;
  BlurParams params;
  _Bool blurs;
  int quality;
} Pass;

static void blur_rows(void *context, uint32_t first, uint32_t end) {
  const Pass *pass = context;
  const uint32_t width = pass->width;
  uint32_t columns = (width + ROWS - 1) & ~(ROWS - 1u);
  void *memory = malloc(((size_t)columns * 2 + 1) * sizeof(v128_t));
  if (!memory) {
    return;
  }
  v128_t *strip = (v128_t *)(((uintptr_t)memory + 15) & ~15u), *spare = strip + columns;
  for (uint32_t y = first; y < end; y += ROWS) {
    int rows = end - y < ROWS ? (int)(end - y) : ROWS;
    _Bool has_any = read_strip(pass->source + (size_t)y * pass->source_stride, pass->source_stride, rows,
                               width, strip);
    uint8_t *to = pass->output + y;
    if (pass->blurs && has_any) {
      blur_strip(strip, spare, to, pass->output_stride, rows, width, &pass->params, pass->quality,
                 ONE_CHANNEL);
      continue;
    }
    for (uint32_t x = 0; x < width; x++) {
      __builtin_memcpy(to + (size_t)x * pass->output_stride, strip + x, rows);
    }
  }
  free(memory);
}

void BoxBlurPassByte(uint8_t *source, int source_stride, uint8_t *output, int output_stride, uint32_t width,
                     uint32_t height, double blur, int quality) {
  if (!width || !height) {
    return;
  }
  Pass pass = {source, source_stride, output, output_stride, width, .quality = quality};
  pass.blurs = getBlurParams(blur, (int)width, &pass.params);
  if (!pass.blurs || quality > 0) {
    in_bands(blur_rows, &pass, height, ROWS, (uint64_t)width * height);
  }
}

// The box blur pass on colours, four rows at a time (box_blur.h).
//
// A blurred layer is often mostly transparent, and can be thousands of pixels wide: then the output is
// cleared a row at a time, and only what the blur can reach from each strip's pixels is worked out.
#include "../threads/helpers.h"
#include "box_blur_strip.h"

enum {
  ROWS = 4,  // of a strip
  GROUP = 4,  // strips written together: 64 bytes, a cache line, of each output row
  GROUP_ROWS = ROWS * GROUP,
};

typedef struct {
  uint32_t left, right;  // right is after the last; 0: nothing
} Columns;

typedef struct {
  const uint8_t *row[ROWS];
} Strip;

static inline uint32_t smaller(uint32_t a, uint32_t b) {
  return a < b ? a : b;
}

// Rows below the picture repeat the strip's first
static inline Strip strip_at(const uint8_t *source, int stride, uint32_t y, uint32_t height) {
  Strip strip;
  for (uint32_t i = 0; i < ROWS; i++) {
    strip.row[i] = source + (size_t)(y + i < height ? y + i : y) * stride;
  }
  return strip;
}

// ---- What is not transparent

static inline _Bool has_pixels(const Strip *strip, uint32_t x) {
  v128_t upper = wasm_v128_or(wasm_v128_load(strip->row[0] + 4 * x), wasm_v128_load(strip->row[1] + 4 * x));
  v128_t lower = wasm_v128_or(wasm_v128_load(strip->row[2] + 4 * x), wasm_v128_load(strip->row[3] + 4 * x));
  return wasm_v128_any_true(wasm_v128_or(upper, lower));
}

// To four columns or so
static Columns visible_columns(const Strip *strip, uint32_t width) {
  Columns columns = {0, width};
  if (width < 4) {
    return columns;
  }
  while (columns.left + 4 <= width && !has_pixels(strip, columns.left)) {
    columns.left += 4;
  }
  if (columns.left + 4 > width) {
    _Bool has_last = columns.left < width && has_pixels(strip, width - 4);
    return has_last ? columns : (Columns){0, 0};
  }
  while (columns.right >= columns.left + 8 && !has_pixels(strip, columns.right - 4)) {
    columns.right -= 4;
  }
  return columns;
}

// What a blur of them changes; the window has to fit
static Columns reached_columns(Columns columns, uint32_t width, const BlurParams *params, int quality) {
  if (!columns.right) {
    return columns;
  }
  uint32_t reach = params ? params->radius * (uint32_t)quality : 0;
  columns.left = columns.left > reach ? (columns.left - reach) & ~3u : 0;
  columns.right = smaller(columns.right + reach, width);
  uint32_t least = params ? 2 * params->radius + 8 : 0;
  if (columns.right - columns.left < least) {
    columns.right = columns.left + least;
    if (columns.right > width) {
      columns = (Columns){0, width};
    }
  }
  return columns;
}

static void clear(uint8_t *output, int stride, uint32_t width, uint32_t height) {
  if (stride == (int)(4 * height)) {
    memset(output, 0, (size_t)width * 4 * height);
    return;
  }
  for (uint32_t x = 0; x < width; x++) {
    memset(output + (size_t)x * stride, 0, 4 * height);
  }
}

static Columns columns_of_group(const Columns *strips, uint32_t count) {
  Columns all = {UINT32_MAX, 0};
  for (uint32_t i = 0; i < count; i++) {
    if (strips[i].right) {
      all.left = smaller(all.left, strips[i].left);
      all.right = strips[i].right > all.right ? strips[i].right : all.right;
    }
  }
  return all;
}

// ---- Strips

static inline void read_strip(const Strip *strip, Columns columns, v128_t *output) {
  const uint32_t width = columns.right - columns.left;
  const uint8_t *row_0 = strip->row[0] + 4 * (size_t)columns.left;
  const uint8_t *row_1 = strip->row[1] + 4 * (size_t)columns.left;
  const uint8_t *row_2 = strip->row[2] + 4 * (size_t)columns.left;
  const uint8_t *row_3 = strip->row[3] + 4 * (size_t)columns.left;
  uint32_t x = 0;
  for (; x + 4 <= width; x += 4) {
    v128_t a = wasm_v128_load(row_0 + 4 * x), b = wasm_v128_load(row_1 + 4 * x);
    v128_t c = wasm_v128_load(row_2 + 4 * x), d = wasm_v128_load(row_3 + 4 * x);
    v128_t ab_low = wasm_i32x4_shuffle(a, b, 0, 4, 1, 5), ab_high = wasm_i32x4_shuffle(a, b, 2, 6, 3, 7);
    v128_t cd_low = wasm_i32x4_shuffle(c, d, 0, 4, 1, 5), cd_high = wasm_i32x4_shuffle(c, d, 2, 6, 3, 7);
    output[x] = wasm_i64x2_shuffle(ab_low, cd_low, 0, 2);
    output[x + 1] = wasm_i64x2_shuffle(ab_low, cd_low, 1, 3);
    output[x + 2] = wasm_i64x2_shuffle(ab_high, cd_high, 0, 2);
    output[x + 3] = wasm_i64x2_shuffle(ab_high, cd_high, 1, 3);
  }
  for (; x < width; x++) {
    output[x] = wasm_i32x4_make(((const int *)row_0)[x], ((const int *)row_1)[x], ((const int *)row_2)[x],
                                ((const int *)row_3)[x]);
  }
}

static inline void write_strip(v128_t *strip, v128_t *spare, uint8_t *output, int step, int bytes,
                               uint32_t width, const BlurParams *params, int quality) {
  if (params) {
    blur_strip(strip, spare, output, step, bytes, width, params, quality, COLORS);
    return;
  }
  for (uint32_t x = 0; x < width; x++) {
    store_column(output + (size_t)x * step, strip[x], bytes);
  }
}

// ---- The picture

void reflashed_box_blur(const uint8_t *source, int source_stride, uint8_t *output, int output_stride,
                        uint32_t width, uint32_t height, const BlurParams *params, int quality) {
  const uint32_t strip_count = (height + ROWS - 1) / ROWS, buffer_width = (width + 3) & ~3u;
  char *memory = malloc((size_t)buffer_width * sizeof(v128_t) * (2 + GROUP) + strip_count * sizeof(Columns) +
                        64);
  if (!memory) {
    return;
  }
  v128_t *strip_columns = (v128_t *)(((uintptr_t)memory + 63) & ~63u);
  v128_t *spare = strip_columns + buffer_width, *group = spare + buffer_width;
  Columns *reached = (Columns *)(group + (size_t)buffer_width * GROUP);

  _Bool is_sparse = !params || (params->radius && params->middle == width - 2 * params->radius);
  if (is_sparse) {
    double work = 0;
    for (uint32_t i = 0; i < strip_count; i++) {
      Strip strip = strip_at(source, source_stride, i * ROWS, height);
      reached[i] = reached_columns(visible_columns(&strip, width), width, params, quality);
      work += reached[i].right - reached[i].left;
    }
    is_sparse = work < 0.85 * width * strip_count;
  }
  if (is_sparse) {
    clear(output, output_stride, width, height);
  }

  for (uint32_t top = 0; top < height; top += GROUP_ROWS) {
    const uint32_t first = top / ROWS, count = smaller(strip_count - first, GROUP);
    const Columns columns = is_sparse ? columns_of_group(reached + first, count) : (Columns){0, width};
    if (!columns.right) {
      continue;
    }
    const uint32_t used_width = columns.right - columns.left;
    BlurParams cropped;
    if (params) {
      cropped = *params;
      cropped.middle -= width - used_width;
    }
    uint8_t *corner = output + (size_t)columns.left * output_stride + 4 * (size_t)top;
    const _Bool is_whole = height - top >= GROUP_ROWS;  // then by way of `group`
    for (uint32_t i = 0; i < count; i++) {
      if (is_sparse && !reached[first + i].right) {
        for (uint32_t x = 0; is_whole && x < used_width; x++) {
          group[x * GROUP + i] = wasm_i32x4_const_splat(0);
        }
        continue;
      }
      const uint32_t y = top + i * ROWS;
      const Strip strip = strip_at(source, source_stride, y, height);
      read_strip(&strip, columns, strip_columns);
      uint8_t *to = is_whole ? (uint8_t *)(group + i) : corner + i * STRIP_BYTES;
      int step = is_whole ? GROUP * STRIP_BYTES : output_stride;
      int bytes = 4 * (int)smaller(height - y, ROWS);
      write_strip(strip_columns, spare, to, step, bytes, used_width, params ? &cropped : NULL, quality);
    }
    for (uint32_t x = 0; is_whole && x < used_width; x++) {
      for (int i = 0; i < GROUP; i++) {
        wasm_v128_store(corner + (size_t)x * output_stride + i * STRIP_BYTES, group[x * GROUP + i]);
      }
    }
  }
  free(memory);
}

typedef struct {
  uint8_t *source;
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
  reflashed_box_blur(pass->source + (size_t)first * pass->source_stride, pass->source_stride,
                     pass->output + 4 * (size_t)first, pass->output_stride, pass->width, end - first,
                     pass->blurs ? &pass->params : NULL, pass->quality);
}

void BoxBlurPass(uint8_t *source, int source_stride, uint8_t *output, int output_stride, uint32_t width,
                 uint32_t height, double blur, int quality) {
  if (!width || !height) {
    return;
  }
  Pass pass = {source, source_stride, output, output_stride, width, .quality = quality};
  pass.blurs = getBlurParams(blur, (int)width, &pass.params);
  if (!pass.blurs || quality > 0) {
    in_bands(blur_rows, &pass, height, GROUP_ROWS, (uint64_t)width * height);
  }
}

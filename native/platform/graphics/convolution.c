// ConvolutionFilter's inner loop. AIR's (air_orig_ConvolutionCore) reads, checks and un-multiplies every
// source pixel once per matrix cell; here each source row is unpacked to floats once and the four channels
// are summed together, in the same order, so the rounding is the same. native/retarget/ir-patches.txt renames
// AIR's.
#include <stddef.h>
#include "../../air_names.h"
#include "canvas.h"
#include "pixels.h"

typedef struct {
  char base[40];
  int width, height;
  float *matrix;
  int field_52;
  float divisor, bias;
  uint8_t preserves_alpha, clamps;  // clamps: beyond the source is its edge, and not `color`
  uint32_t color;
} Filter;

_Static_assert(offsetof(Filter, color) == 68, "ConvolutionFilter");

enum { MAX_MATRIX_SIZE = 64, MAX_WIDTH = 8192 };

_Bool air_orig_ConvolutionCore(const Filter *filter, Canvas *source, const SRect *source_rect, Canvas *output,
                               const SRect *output_rect, const SRect *source_bounds);

void *malloc(unsigned long size);
void free(void *memory);

// ---- Reading the source

typedef struct {
  const uint32_t *pixels;
  int stride;  // in pixels
  int width, height;
  _Bool is_premultiplied;
  _Bool clamps;
  uint32_t color;  // beyond its edges, unless it clamps
} Source;

static inline int clamp(int value, int count) {
  return value < 0 ? 0 : value < count ? value : count - 1;
}

static inline _Bool is_in(int value, int count) {
  return value >= 0 && value < count;
}

// Its four channels as floats, not multiplied by alpha
static inline v128_t unpack(uint32_t pixel, _Bool is_premultiplied) {
  uint32_t alpha = pixel >> 24;
  _Bool is_multiplied = is_premultiplied && pixel && alpha != 255;
  if (is_multiplied && ((pixel & 255) > alpha || (pixel >> 8 & 255) > alpha || (pixel >> 16 & 255) > alpha)) {
    pixel = UnMultiplyColor(pixel);
    is_multiplied = 0;
  }
  v128_t channels = wasm_u32x4_extend_low_u16x8(wasm_u16x8_extend_low_u8x16(wasm_i32x4_make(pixel, 0, 0, 0)));
  if (is_multiplied) {
    uint32_t factor = unmultiplyTable[alpha];
    channels = wasm_i32x4_mul(channels, wasm_i32x4_make(factor, factor, factor, 256));
    channels = wasm_u32x4_shr(wasm_i32x4_add(channels, wasm_i32x4_const_splat(127)), 8);
  }
  return wasm_f32x4_convert_i32x4(channels);
}

static void unpack_row(const Source *source, int left, int y, int count, v128_t *output) {
  const v128_t color = unpack(source->color, 0);
  if (!source->clamps && !is_in(y, source->height)) {
    for (int i = 0; i < count; i++) {
      output[i] = color;
    }
    return;
  }
  const uint32_t *row = source->pixels + clamp(y, source->height) * source->stride;
  for (int i = 0; i < count; i++) {
    int x = left + i;
    _Bool has_pixel = source->clamps || is_in(x, source->width);
    output[i] = has_pixel ? unpack(row[clamp(x, source->width)], source->is_premultiplied) : color;
  }
}

static inline uint32_t alpha_at(const Source *source, int x, int y) {
  _Bool has_pixel = source->clamps || (is_in(x, source->width) && is_in(y, source->height));
  uint32_t pixel = has_pixel
                       ? source->pixels[clamp(y, source->height) * source->stride + clamp(x, source->width)]
                       : source->color;
  return pixel >> 24;
}

// ---- Summing

typedef struct {
  int row, column;
  float value;
} Cell;

static int find_used_cells(const Filter *filter, Cell *cells) {
  int count = 0;
  for (int i = 0; i < filter->width * filter->height; i++) {
    if (filter->matrix[i] != 0) {
      cells[count++] = (Cell){i / filter->width, i % filter->width, filter->matrix[i]};
    }
  }
  return count;
}

static inline uint32_t to_pixel(v128_t channels) {
  v128_t whole = wasm_i32x4_trunc_sat_f32x4(wasm_f32x4_nearest(channels));
  whole = wasm_i32x4_min(wasm_i32x4_max(whole, wasm_i32x4_const_splat(0)), wasm_i32x4_const_splat(255));
  whole = wasm_i16x8_narrow_i32x4(whole, whole);
  return wasm_i32x4_extract_lane(wasm_u8x16_narrow_i16x8(whole, whole), 0);
}

_Bool ConvolutionFilter_PerformCoreFilter(const Filter *filter, Canvas *source_canvas,
                                          const SRect *source_rect, Canvas *output_canvas,
                                          const SRect *output_rect, const SRect *source_bounds) {
  const int columns = filter->width, rows = filter->height;
  const int width = output_rect->right - output_rect->left, height = output_rect->bottom - output_rect->top;
  Source source = {
      .width = source_bounds->right - source_bounds->left,
      .height = source_bounds->bottom - source_bounds->top,
      .is_premultiplied = source_canvas->type[0] == PREMULTIPLIED_CANVAS,
      .clamps = filter->clamps,
      .color = filter->color,
  };
  _Bool is_usual = columns >= 1 && rows >= 1 && columns <= MAX_MATRIX_SIZE && rows <= MAX_MATRIX_SIZE &&
                   width >= 1 && height >= 1 && width <= MAX_WIDTH && source.width >= 1 &&
                   source.height >= 1 && source_canvas != output_canvas;
  if (!is_usual) {
    return air_orig_ConvolutionCore(filter, source_canvas, source_rect, output_canvas, output_rect,
                                    source_bounds);
  }

  int source_stride, output_stride;
  source.pixels = (const uint32_t *)CalcStartOffset(source_canvas, &(SRect){0}, &source_stride);
  uint32_t *output = (uint32_t *)CalcStartOffset(output_canvas, output_rect, &output_stride);
  if (!source.pixels || !output) {
    return 0;
  }
  source.stride = source_stride >> 2;
  output_stride >>= 2;

  // the unpacked source rows that the matrix covers, one after the other round and round; then the cells
  const int row_length = width + columns - 1;
  char *memory = malloc(((unsigned long)row_length * rows + 1) * sizeof(v128_t) +
                        columns * rows * sizeof(Cell));
  if (!memory) {
    return air_orig_ConvolutionCore(filter, source_canvas, source_rect, output_canvas, output_rect,
                                    source_bounds);
  }
  v128_t *unpacked = (v128_t *)(((uintptr_t)memory + 15) & ~15);
  Cell *cells = (Cell *)(unpacked + row_length * rows);
  const int used = find_used_cells(filter, cells);

  const v128_t factor = wasm_f32x4_splat(filter->divisor == 0 ? 1.0f : 1.0f / filter->divisor);
  const v128_t bias = wasm_f32x4_splat(filter->bias + (float)-0x1.fef9dcp-2);
  const int left = columns / -2 + source_rect->left, top = rows / -2 + source_rect->top;
  const _Bool is_premultiplied = output_canvas->type[0] == PREMULTIPLIED_CANVAS;
  int unpacked_rows = 0;
  for (int y = 0; y < height; y++, output += output_stride) {
    for (; unpacked_rows < y + rows; unpacked_rows++) {
      unpack_row(&source, left, top + unpacked_rows, row_length,
                 unpacked + unpacked_rows % rows * row_length);
    }
    const v128_t *cell_rows[used + 1];
    v128_t values[used + 1];
    for (int i = 0; i < used; i++) {
      cell_rows[i] = unpacked + (y + cells[i].row) % rows * row_length + cells[i].column;
      values[i] = wasm_f32x4_splat(cells[i].value);
    }
    for (int x = 0; x < width; x++) {
      v128_t sum = wasm_f32x4_const_splat(0);
      for (int i = 0; i < used; i++) {
        sum = wasm_f32x4_add(sum, wasm_f32x4_mul(values[i], cell_rows[i][x]));
      }
      uint32_t pixel = to_pixel(wasm_f32x4_add(bias, wasm_f32x4_mul(factor, sum)));
      uint32_t alpha = pixel >> 24;
      pixel |= 0xff000000;
      if (is_premultiplied) {
        if (filter->preserves_alpha) {
          alpha = alpha_at(&source, source_rect->left + x, source_rect->top + y);
        }
        if (alpha != 255) {
          pixel = PreMultiplyColor(pixel, alpha);
        }
      }
      output[x] = pixel;
    }
  }
  free(memory);
  return 1;
}

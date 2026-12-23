/* From runs to pixels. CRaster_PaintAARuns draws a row of pixels: a pixel at the edge of a run adds up what
   its runs have of it, and the pixels between are drawn as a span.

   Replaces AIR's functions (native/retarget/ir-patches.txt), with the same results. */
#include "blend_steps.h"

void CRaster_DrawRGBASlab(Raster *, int first_pixel, int end_pixel, const Color *);
void CRaster_DrawRGBAPixel(Raster *, int pixel, const Color *);
void RRun_CalcColor(Run *, int pixel, int y, Color *);
void air_orig_PaintAARuns(Raster *);
void air_orig_CompositeSlab(Raster *, int first_pixel, int end_pixel, Fill **, int count);

static inline int log2_of(int antialias) {
  return antialias >> 1; /* of 2 and 4 */
}

/* The colour of a run at a pixel: the sum of its sub-scanlines' */

/* Fills with blend modes give channels of more than 8 bits, whose sums do not fit into 16: 32 bits for each
 * half */
static inline Color multiply_halves(Color color, uint32_t factor) {
  return (Color)((uint32_t)(color >> 32) * factor) << 32 | (uint32_t)((uint32_t)color * factor);
}

static inline Color add_halves(Color a, Color b) {
  return (Color)((uint32_t)(a >> 32) + (uint32_t)(b >> 32)) << 32 | (uint32_t)((uint32_t)a + (uint32_t)b);
}

static inline Color surface_color(Raster *raster, int pixel) {
  uint32_t *address = surface_pixels(raster, pixel, pixel + 1);
  if (address) {
    return load_pixel(raster, address);
  }
  Color color = 0;
  raster->get_surface(raster, pixel, pixel + 1, &color);
  return color;
}

static __attribute__((noinline)) Color blended_run_color(Run *run, int pixel, int y) {
  Raster *raster = run->fills[0][0]->raster;
  Color surface = surface_color(raster, pixel);
  const BlendPlan *plan;
  if (!run->differs) {
    plan = blend_plan(raster, run->fills[0], run->fill_count[0]);
    if (plan) {
      return multiply_halves(blend_pixel(&plan->for_pixels, surface), run->depth);
    }
  } else {
    Color sum = 0;
    int level = run->depth;
    while (level && (plan = blend_plan(raster, run->fills[level - 1], run->fill_count[level - 1]))) {
      sum = add_halves(sum, blend_pixel(&plan->for_pixels, surface));
      level--;
    }
    if (!level) {
      return sum;
    }
  }
  Color color;
  RRun_CalcColor(run, pixel, y, &color);
  return color;
}

static inline Color fill_color(Fill *fill, int pixel, uint32_t position, int is_opaque) {
  if (fill->position != position) {
    if (fill->type != FILL_SOLID) {
      fill->calculate_color(fill, pixel);
      if (is_opaque && fill->type != FILL_WITH_ALPHA) {
        ((uint16_t *)&fill->color)[3] = 255;
      }
    }
    fill->position = position;
  }
  return fill->color;
}

static inline int same_fills(Fill **a, Fill **b, int count) {
  for (int i = 0; i < count; i++) {
    if (a[i] != b[i]) {
      return 0;
    }
  }
  return 1;
}

static inline Color run_color(Run *run, int pixel, int y) {
  if (run->blends) {
    return blended_run_color(run, pixel, y);
  }
  uint32_t position = (uint32_t)y << 16 | (pixel & 0xffff);
  Color sum = 0;
  if (!run->see_through) {
    if (!run->differs) {
      return fill_color(run->fills[run->depth - 1][0], pixel, position, 1) * run->depth;
    }
    for (int level = run->depth - 1; level >= 0; level--) {
      sum += fill_color(run->fills[level][0], pixel, position, 1);
    }
    return sum;
  }

  Color color = 0;
  Fill **last_fills = 0;
  int last_count = 0;
  for (int level = run->depth - 1; level >= 0; level--) {
    Fill **fills = run->fills[level];
    int count = run->fill_count[level];
    if (!last_fills || count != last_count || !same_fills(fills, last_fills, count)) {
      last_fills = fills;
      last_count = count;
      color = count ? fill_color(fills[count - 1], pixel, position, 0) : 0;
      for (int i = count - 2; i >= 0; i--) {
        color = over(color, fill_color(fills[i], pixel, position, 0));
      }
      if (!run->differs) {
        return color * run->depth;
      }
    }
    sum += color;
  }
  return sum;
}

/* Pixels at the edges of runs */

typedef struct {
  Raster *raster;
  int shift; /* divides by the number of samples in a pixel, antialias * antialias */
  int first_pixel, end_pixel;
  int pixel;
  Color sum; /* of its samples so far */
} EdgePixel;

static inline void draw_edge_pixel(EdgePixel *edge) {
  Raster *raster = edge->raster;
  Color color = edge->sum;
  edge->sum = 0;
  if (alpha_of(color)) {
    color = color >> edge->shift & CHANNELS;
  } else if (raster->shows_surface || edge->pixel >= edge->end_pixel || edge->pixel < edge->first_pixel) {
    return;
  }
  if (alpha_of(color) != 255 && raster->shows_surface) {
    uint32_t *address = surface_pixels(raster, edge->pixel, edge->pixel + 1);
    if (address) {
      store_pixel(address, over(load_pixel(raster, address), color));
      return;
    }
  }
  CRaster_DrawRGBAPixel(raster, edge->pixel, &color);
}

static inline void add_samples(EdgePixel *edge, int pixel, Color color, int samples, int blends) {
  if (edge->pixel != pixel) {
    draw_edge_pixel(edge);
    edge->pixel = pixel;
  }
  if (blends) {
    edge->sum = add_halves(edge->sum, multiply_halves(color, samples));
  } else {
    edge->sum += color * samples;
  }
}

/* Spans */

static inline void set_pixels(uint32_t *pixel, int count, Color color) {
  v128_t channels = wasm_i64x2_splat(color & CHANNELS);
  v128_t pixels = wasm_u8x16_narrow_i16x8(channels, channels);
  for (; count >= 4; count -= 4, pixel += 4) {
    wasm_v128_store(pixel, pixels);
  }
  for (; count > 0; count--, pixel++) {
    wasm_v128_store32_lane(pixel, pixels, 0);
  }
}

typedef struct {
  int count;
  v128_t colors[MOST_FILLS];
  v128_t rests[MOST_FILLS]; /* 256 - alpha */
} Layers;

/* over() with each of the layers, from the lowest up, for two pixels */
static inline v128_t composite_two(const Layers *layers, v128_t pixels) {
  for (int i = layers->count - 1; i >= 0; i--) {
    v128_t below = wasm_u16x8_shr(wasm_i16x8_mul(pixels, layers->rests[i]), 8);
    pixels = wasm_v128_and(wasm_i16x8_add(layers->colors[i], below), wasm_i16x8_const_splat(255));
  }
  return pixels;
}

static inline void composite_pixels(Raster *raster, uint32_t *pixel, int count, const Layers *layers) {
  v128_t alpha = wasm_i64x2_splat(surface_alpha(raster));
  for (; count >= 4; count -= 4, pixel += 4) {
    v128_t four = wasm_v128_load(pixel);
    v128_t low = composite_two(layers, wasm_v128_or(alpha, wasm_u16x8_extend_low_u8x16(four)));
    v128_t high = composite_two(layers, wasm_v128_or(alpha, wasm_u16x8_extend_high_u8x16(four)));
    wasm_v128_store(pixel, wasm_u8x16_narrow_i16x8(low, high));
  }
  for (; count > 0; count--, pixel++) {
    v128_t one = wasm_u16x8_extend_low_u8x16(wasm_v128_load32_zero(pixel));
    one = composite_two(layers, wasm_v128_or(alpha, one));
    wasm_v128_store32_lane(pixel, wasm_u8x16_narrow_i16x8(one, one), 0);
  }
}

static inline int are_plain(Fill **fills, int count) {
  for (int i = 0; i < count; i++) {
    if (fills[i]->type != FILL_SOLID || fills[i]->blend || fills[i]->transparency >= 2) {
      return 0;
    }
  }
  return count >= 1;
}

void CRaster_CompositeSlab(Raster *raster, int first, int end, Fill **fills, int count) {
  uint32_t *pixels = end > first && are_plain(fills, count) ? surface_pixels(raster, first, end) : 0;
  if (!pixels) {
    air_orig_CompositeSlab(raster, first, end, fills, count);
    return;
  }

  Fill *lowest = fills[count - 1];
  if (!lowest->transparency) {
    Color color = lowest->color;
    for (int i = count - 2; i >= 0; i--) {
      color = over(color, fills[i]->color);
    }
    set_pixels(pixels, end - first, color);
    return;
  }

  Layers layers;
  layers.count = count;
  for (int i = 0; i < count; i++) {
    layers.colors[i] = wasm_i64x2_splat(fills[i]->color);
    layers.rests[i] = wasm_i16x8_splat(256 - alpha_of(fills[i]->color));
  }
  composite_pixels(raster, pixels, end - first, &layers);
}

#define SPAN 256

/* A span whose sub-scanlines are not all the same, or not all there. `color` is the run's, if `has_color`;
   both are set where it is the same all along the span */
static __attribute__((noinline)) void draw_mixed_span(Raster *raster, Run *run, int first, int end, int y,
                                                      Color *color, int *has_color) {
  int shift = log2_of(raster->antialias);
  Color colors[SPAN] __attribute__((aligned(16)));
  for (int next; first < end; first = next) {
    next = end < first + SPAN ? end : first + SPAN;
    if (run->varies) {
      for (int pixel = first; pixel < next; pixel++) {
        colors[pixel - first] = run_color(run, pixel, y) >> shift & CHANNELS;
      }
    } else {
      if (!*has_color) {
        *color = run_color(run, first, y);
        *has_color = 1;
      }
      Color average = *color >> shift & CHANNELS;
      for (int i = 0; i < next - first; i++) {
        colors[i] = average;
      }
    }
    if (run->depth == raster->antialias && !run->see_through) {
      raster->draw_colors(raster, first, next, colors, raster->shows_surface != 0);
    } else {
      CRaster_DrawRGBASlab(raster, first, next, colors);
    }
  }
}

/* A span with the same fills in all sub-scanlines */
static inline void draw_even_span(Raster *raster, Run *run, int first, int end) {
  Fill **fills = run->fills[0];
  int count = run->fill_count[0];
  const BlendPlan *plan = run->blends ? blend_plan(raster, fills, count) : 0;
  if (plan) {
    blend_span(raster, first, end, &plan->for_spans);
  } else if (run->see_through) {
    CRaster_CompositeSlab(raster, first, end, fills, count);
  } else {
    fills[0]->draw(fills[0], first, end, 1);
  }
}

static inline void paint_run(Raster *raster, Run *run, int y, EdgePixel *edge) {
  int antialias = raster->antialias;
  int shift = log2_of(antialias);
  int first = run->start >> shift, last = run->end >> shift;
  int samples_before = run->start & (antialias - 1), samples_after = run->end & (antialias - 1);
  if (first == last) {
    add_samples(edge, last, run_color(run, last, y), samples_after - samples_before, run->blends);
    return;
  }

  Color color = 0;
  int has_color = 0;
  if (samples_before) {
    color = run_color(run, first, y);
    has_color = 1;
    add_samples(edge, first, color, antialias - samples_before, run->blends);
    first++;
  }
  if (first < last) {
    if (!run->differs && run->depth == antialias) {
      draw_even_span(raster, run, first, last);
    } else {
      draw_mixed_span(raster, run, first, last, y, &color, &has_color);
    }
  }
  if (samples_after) {
    if (run->varies || !has_color) {
      color = run_color(run, last, y);
    }
    add_samples(edge, last, color, samples_after, run->blends);
  }
}

void CRaster_PaintAARuns(Raster *raster) {
  int antialias = raster->antialias;
  if (antialias != 4 && antialias != 2) {
    air_orig_PaintAARuns(raster);
    return;
  }
  int shift = log2_of(antialias);
  int y = raster->y >> shift;
  CRaster_SetYCoord(raster, y);
  new_blend_row();

  EdgePixel edge = {
      .raster = raster,
      .shift = 2 * shift,
      .first_pixel = raster->start_x >> shift,
      .end_pixel = raster->end_x >> shift,
      .pixel = -32000, /* none */
  };
  Run *run = raster->runs;
  raster->runs = 0;
  for (; run; run = run->next) {
    if (run->depth) {
      paint_run(raster, run, y, &edge);
    }
  }
  draw_edge_pixel(&edge);
}

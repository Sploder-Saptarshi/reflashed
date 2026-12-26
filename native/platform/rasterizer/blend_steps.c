/* Blend modes. AIR goes through the nested layers (BlendStack) for each pixel. With solid fills everything
   but the surface's pixel is the same all along the row, so that the fills come to a few steps: a mode, and
   the colour to blend. */
#include "blend_steps.h"
#include "../threads/helpers.h"

enum {
  MODE_NORMAL = 1,
  MODE_LAYER = 2,
  MODE_ALPHA = 11,
  MODE_ERASE = 12,
  MODE_SHADER = 15,
};

enum { FOR_PIXELS, FOR_SPANS };

/* A fill's BlendStack: the layers around it, from the outside in, and itself */
static inline int layer_count(const uint8_t *stack) {
  return stack[0];
}

static inline void set_layer(uint8_t *stack, int layer) {
  stack[1] = layer;
}

static inline int layer_id(const uint8_t *stack, int layer) {
  return ((const uint16_t *)(stack + 2))[layer];
}

static inline int layer_mode(const uint8_t *stack, int layer) {
  return stack[50 + layer];
}

#define ONLY_THIS_LAYER 0x80 /* with set_layer */

void *BlendStack_GetColorMap(uint8_t *stack, Raster *, int *layer);
void ApplyColorMap(void *color_map, Color *, int count);
void reflashed_blend_rgb(const Color *, Color *below, int count, int mode, int is_solid, void *shader);
void air_orig_BlendPixel(const Color *, Color *below, int mode, void *shader);

static inline void add_step(BlendSteps *steps, int mode, Color color, int purpose) {
  if (!steps->covers_surface) {
    steps->steps[steps->count++] = (BlendStep){mode, color};
  } else if (purpose == FOR_SPANS) {
    reflashed_blend_rgb(&color, &steps->color, 1, mode, 1, 0);
  } else {
    air_orig_BlendPixel(&color, &steps->color, mode, 0);
  }
}

static inline int needs_alpha(const uint8_t *stack, int layer) {
  for (; layer < layer_count(stack); layer++) {
    if (layer_mode(stack, layer) == MODE_ALPHA || layer_mode(stack, layer) == MODE_ERASE) {
      return 1;
    }
  }
  return 0;
}

/* Adds the steps of the fills in one layer, from the lowest up: fills[count - 1] and those before it.
   `outer`: the layer around it, -1 for the outermost. Returns how many fills are left, or -1 if it takes
   AIR's code. */
static int add_layer(BlendSteps *steps, Fill **fills, int count, int outer, int purpose) {
  int shared = outer > 0 ? outer : 0;
  int id = layer_id(fills[count - 1]->blend, shared);
  while (count > 0) {
    Fill *fill = fills[count - 1];
    uint8_t *stack = fill->blend;
    if (!stack || shared >= layer_count(stack) || layer_id(stack, shared) != id) {
      return count;
    }

    int layer = outer + 1, mode;
    while ((mode = layer_mode(stack, layer)) == MODE_NORMAL && ++layer < layer_count(stack)) {
    }
    if (mode == MODE_SHADER) {
      return -1;
    }
    if (outer < 0 && !fill->raster->is_opaque && needs_alpha(stack, layer)) {
      count--;
      continue;
    }

    uint8_t *above = count > 1 ? fills[count - 2]->blend : 0;
    int is_shared = above && layer_count(stack) > layer && layer_count(above) > layer &&
                    layer_id(stack, layer) == layer_id(above, layer);
    if (is_shared) {
      BlendSteps inside;
      inside.count = 0;
      inside.covers_surface = 1; /* a layer starts empty */
      inside.color = 0;
      count = add_layer(&inside, fills, count, layer, purpose);
      if (count < 0) {
        return -1;
      }
      set_layer(stack, layer);
      void *color_map = BlendStack_GetColorMap(stack, fill->raster, 0);
      if (color_map) {
        ApplyColorMap(color_map, &inside.color, 1);
      }
      add_step(steps, mode, inside.color, purpose);
      continue;
    }

    Color color = fill->color;
    set_layer(stack, layer | ONLY_THIS_LAYER);
    /* AIR's CompositeBlendSlab leaves out the colour transforms where its CalcBlendColor doesn't */
    if (purpose == FOR_PIXELS || mode > MODE_NORMAL) {
      int next = 0;
      void *color_map;
      while ((color_map = BlendStack_GetColorMap(stack, fill->raster, &next))) {
        ApplyColorMap(color_map, &color, 1);
      }
    }
    add_step(steps, mode, color, purpose);
    count--;
  }
  return count;
}

static int add_fills(BlendSteps *steps, Fill **fills, int count, int covers_surface, int purpose) {
  steps->count = 0;
  steps->covers_surface = covers_surface;
  if (covers_surface) {
    steps->color = fills[--count]->color;
  }
  while (count > 0) {
    if (fills[count - 1]->blend) {
      count = add_layer(steps, fills, count, -1, purpose);
      if (count < 0) {
        return 0;
      }
    } else {
      add_step(steps, MODE_NORMAL, fills[--count]->color, purpose);
    }
  }
  return 1;
}

static int make_plan(BlendPlan *plan, Raster *raster, Fill **fills, int count) {
  for (int i = 0; i < count; i++) {
    Fill *fill = fills[i];
    int is_multiplied = fill->blend || fill->transparency < 2;
    if (fill->type != FILL_SOLID || fill->raster != raster || !is_multiplied ||
        fill->composite != CRaster_CompositeSolidSlab) {
      return 0;
    }
  }
  Fill *lowest = fills[count - 1];
  int covers_surface = !lowest->transparency && !lowest->blend;
  if (covers_surface && alpha_of(lowest->color) != 255) {
    return 0;
  }
  return add_fills(&plan->for_pixels, fills, count, covers_surface, FOR_PIXELS) &&
         add_fills(&plan->for_spans, fills, count, covers_surface, FOR_SPANS);
}

/* The plans of the row that a thread paints, by a hash of the fills */
#define PLANS_BITS 7

typedef struct {
  int row;
  int count;
  Fill *fills[MOST_FILLS];
  int is_possible;
  BlendPlan plan;
} KeptPlan;

static KeptPlan plans[THREAD_COUNT][1 << PLANS_BITS];

static int rows[THREAD_COUNT];

void new_blend_row(void) {
  rows[helper_index()]++;
}

const BlendPlan *blend_plan(Raster *raster, Fill **fills, int count) {
  if (count < 1 || count > MOST_FILLS) {
    return 0;
  }
  uint32_t hash = count;
  for (int i = 0; i < count; i++) {
    hash = (hash ^ (uint32_t)fills[i]) * 0x9e3779b1u;
  }
  const int thread = helper_index(), row = rows[thread];
  KeptPlan *kept = &plans[thread][hash >> (32 - PLANS_BITS)];

  int is_same = kept->count == count && kept->row == row;
  for (int i = 0; is_same && i < count; i++) {
    is_same = kept->fills[i] == fills[i];
  }
  if (!is_same) {
    kept->count = count;
    kept->row = row;
    for (int i = 0; i < count; i++) {
      kept->fills[i] = fills[i];
    }
    kept->is_possible = make_plan(&kept->plan, raster, fills, count);
  }
  return kept->is_possible ? &kept->plan : 0;
}

Color blend_pixel(const BlendSteps *steps, Color surface) {
  if (steps->covers_surface) {
    return steps->color;
  }
  Color result = surface;
  for (int i = 0; i < steps->count; i++) {
    Color color = steps->steps[i].color;
    int mode = steps->steps[i].mode;
    if (mode > MODE_LAYER) {
      air_orig_BlendPixel(&color, &result, mode, 0);
      continue;
    }
    /* over(), for channels that may have more than 8 bits */
    uint32_t rest = 256 - alpha_of(color);
    uint32_t low = ((uint32_t)result * rest >> 8) + (uint32_t)color;
    uint32_t high = ((uint32_t)(result >> 32) * rest >> 8) + (uint32_t)(color >> 32);
    result = ((Color)high << 32 | low) & CHANNELS;
  }
  return result;
}

#define SPAN 256

void blend_span(Raster *raster, int first, int end, const BlendSteps *steps) {
  Color colors[SPAN] __attribute__((aligned(16)));
  if (steps->covers_surface) {
    v128_t color = wasm_i64x2_splat(steps->color);
    int count = end - first < SPAN ? end - first : SPAN;
    for (int i = 0; i < count; i += 2) {
      wasm_v128_store(colors + i, color);
    }
  }
  for (int next; first < end; first = next) {
    next = end - first > SPAN ? first + SPAN : end;
    if (!steps->covers_surface) {
      raster->get_surface(raster, first, next, colors);
      for (int i = 0; i < steps->count; i++) {
        const BlendStep *step = &steps->steps[i];
        reflashed_blend_rgb(&step->color, colors, next - first, step->mode, 1, 0);
      }
    }
    raster->draw_colors(raster, first, next, colors, 0);
  }
}

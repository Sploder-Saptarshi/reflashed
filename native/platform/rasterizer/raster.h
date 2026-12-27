/* AIR's rasteriser (CRaster), as far as the code in this folder uses it. The structures are AIR's.

   For antialiasing the surface is 2 or 4 times as wide and high as it has pixels; x and y are in that measure
   unless they are called pixels. */
#pragma once
#include <stdint.h>
#include <wasm_simd128.h>
#include "../../air_names.h"

/* A colour multiplied by its alpha, 16 bits for each channel so that several can be added up. Alpha is on top
 */
typedef uint64_t Color;

#define CHANNELS 0x00ff00ff00ff00ffull

typedef struct Raster Raster;
typedef struct Fill Fill;

enum FillType {
  FILL_SOLID = 0,
  FILL_BITMAP = 1,
  FILL_OF_SURFACE = 3, /* text for LCDs: its colour depends on what is on the surface */
  FILL_OF_GLYPHS = 4, /* text from distance fields */
  FILL_CLIP = 5, /* a mask's shape, which is not drawn */
  FILL_BITMAP_3D = 6,
  FILL_WITH_ALPHA = 8, /* gives its alpha itself, also when it is opaque */
};

struct Fill { /* RColor */
  void *vtable;
  uint32_t position; /* of the pixel that `color` is of */
  uint32_t order; /* the higher ones cover the lower ones */
  Color color __attribute__((packed, aligned(4)));
  Raster *raster;
  Fill *next, *previous; /* among the visible ones, the topmost first */
  Fill *hint; /* what it was above when it last was visible */
  int unused36;
  Fill *clip; /* the masks that it is seen through: a list that ends with LAST_CLIP */
  uint8_t
      transparency; /* 0: covers what is below. 2 or more: its colour has not been multiplied by its alpha */
  uint8_t visible; /* with the non-zero rule, the winding number */
  uint8_t type; /* enum FillType */
  uint8_t unused47;
  int unused48;
  void (*draw)(Fill *, int first_pixel, int end_pixel, int);
  void (*composite)(Fill *, int first_pixel, int end_pixel, Color *);
  void (*calculate_color)(Fill *, int pixel);
  int unused64;
  uint8_t *blend; /* BlendStack, if it or a layer around it has a blend mode (blend_steps.c) */
};

#define LAST_CLIP ((Fill *)1)
#define MOST_FILLS 24

/* A part of a row of pixels, with the fills that are visible in each of its sub-scanlines */
typedef struct Run { /* RRun */
  struct Run *next;
  int start, end;
  int depth; /* how many sub-scanlines there are */
  uint8_t varies; /* from pixel to pixel: not only solid fills */
  uint8_t differs; /* between the sub-scanlines */
  uint8_t see_through; /* has more than one fill, or a transparent one */
  uint8_t blends;
  uint8_t fill_count[16];
  Fill *fills[][MOST_FILLS]; /* of each sub-scanline, the topmost first */
} Run;

typedef struct { /* RRunAllocator */
  int used, count;
  char *block;
  int unused12, unused16, unused20;
  int run_size;
} RunAllocator;

enum EdgeKind {
  EDGE_LINE = 1,
  EDGE_CURVE,
  EDGE_STEEP_CURVE,
  EDGE_LINE_FLOAT,
  EDGE_CURVE_FLOAT,
  EDGE_STEEP_CURVE_FLOAT
};

enum EdgeRule { RULE_TWO_FILLS = 0, RULE_EVEN_ODD = 1, RULE_NON_ZERO = 2 };

/* Where a line or curve is, and how that changes from step to step. In 16.16 for the kinds without _FLOAT */
typedef union {
  struct {
    int x, y, dx, dy, ddx, ddy;
  } fixed;

  struct {
    float x, y, dx, dy, ddx, ddy;
  } real;
} EdgePosition;

typedef struct Edge { /* RActiveEdge */
  struct Edge *next, *previous;
  int x;
  int end_y;
  EdgePosition at;
  int steps;
  Fill *left, *right;
  int8_t winding;
  int8_t type;
  uint8_t rule; /* enum EdgeRule */
  uint8_t kind; /* enum EdgeKind */
} Edge;

/* An edge that has not become active, in the list of the row it starts in */
typedef struct WaitingEdge { /* REdge */
  int unused0;
  struct WaitingEdge *next;
  Fill *fills[2];
} WaitingEdge;

struct Raster { /* CRaster */
  Fill *top_fill, *bottom_fill;
  uint8_t edges_moved; /* and so may be out of order */
  Edge *edges;
  WaitingEdge **waiting_edges; /* by y */
  int unused20;
  int end_y;
  int y;
  int shape_top;
  int unused36[3];
  Run *runs; /* of this row of pixels */
  Run *current_run; /* where the next slab starts */
  int unused56;
  uint32_t *row; /* where the surface's row of pixels is */
  int unused64[2];
  int antialias; /* sub-scanlines in a row of pixels: 1, 2 or 4; BitmapData.drawWithQuality has 8 and 16 too
                  */
  int unused76[3];
  uint8_t shows_surface; /* not once the background is a fill of its own */
  RunAllocator *run_allocator;
  int unused96[4];
  int start_x, end_x;
  int first_y;
  int unused124[22];
  int slab_start;
  int unused216;
  int most_fills;
  uint8_t unused224;
  uint8_t is_opaque; /* the alpha of its pixels counts as 255, but for format 2 */
  char *surface;
  int unused232;
  int bytes_per_row;
  int format;
  int height;
  int row_offset; /* in pixels */
  void (*draw_colors)(Raster *, int first_pixel, int end_pixel, const Color *, int);
  void (*get_surface)(Raster *, int first_pixel, int end_pixel, Color *);
  int unused260[28];
  int edges_of_type[];
};

#define IS_AT(structure, member, offset) \
  _Static_assert(__builtin_offsetof(structure, member) == offset, #structure "." #member)
IS_AT(Fill, raster, 20);
IS_AT(Fill, clip, 40);
IS_AT(Fill, draw, 52);
IS_AT(Fill, blend, 68);
IS_AT(Run, fill_count, 20);
IS_AT(Run, fills, 36);
IS_AT(RunAllocator, run_size, 24);
IS_AT(Edge, steps, 40);
IS_AT(Edge, winding, 52);
IS_AT(Raster, edges_moved, 8);
IS_AT(Raster, waiting_edges, 16);
IS_AT(Raster, y, 28);
IS_AT(Raster, runs, 48);
IS_AT(Raster, row, 60);
IS_AT(Raster, antialias, 72);
IS_AT(Raster, shows_surface, 88);
IS_AT(Raster, run_allocator, 92);
IS_AT(Raster, start_x, 112);
IS_AT(Raster, first_y, 120);
IS_AT(Raster, slab_start, 212);
IS_AT(Raster, most_fills, 220);
IS_AT(Raster, is_opaque, 225);
IS_AT(Raster, surface, 228);
IS_AT(Raster, bytes_per_row, 236);
IS_AT(Raster, row_offset, 248);
IS_AT(Raster, get_surface, 256);
IS_AT(Raster, edges_of_type, 372);
#undef IS_AT

void CRaster_SetYCoord(Raster *, int pixel_y);
void CRaster_DrawRGBSlab32(Raster *, int first_pixel, int end_pixel, const Color *, int);
void CRaster_GetBackground32(Raster *, int first_pixel, int end_pixel, Color *);
void CRaster_CompositeSolidSlab(Fill *, int first_pixel, int end_pixel, Color *);

/* Colours */

static inline uint32_t alpha_of(Color color) {
  return color >> 48;
}

/* color over another, each channel: color + (below * (256 - alpha) >> 8). In two halves, as AIR does it */
static inline Color over(Color below, Color color) {
  return (color + (below * (256 - alpha_of(color)) >> 8 & 0x00ffffff00ffffffull)) & CHANNELS;
}

/* The surface, if it has 32 bits for a pixel and AIR's plain functions draw on it: the address of the first
   pixel, or 0 if it is not such a surface or the row does not have these pixels */
static inline uint32_t *surface_pixels(Raster *raster, int first_pixel, int end_pixel) {
  int has_32_bits = raster->format == 1 || raster->format == 2;
  if (!has_32_bits || !raster->row || raster->get_surface != CRaster_GetBackground32 ||
      raster->draw_colors != CRaster_DrawRGBSlab32) {
    return 0;
  }
  uint32_t *row = raster->row + raster->row_offset;
  char *end = raster->surface + raster->bytes_per_row * raster->height;
  return (char *)(row + end_pixel) <= end ? row + first_pixel : 0;
}

/* What to add to the pixels of a surface whose alpha does not count */
static inline Color surface_alpha(Raster *raster) {
  return raster->is_opaque && raster->format != 2 ? 0x00ff000000000000ull : 0;
}

static inline Color load_pixel(Raster *raster, const uint32_t *pixel) {
  v128_t channels = wasm_u16x8_extend_low_u8x16(wasm_v128_load32_zero(pixel));
  return wasm_i64x2_extract_lane(channels, 0) | surface_alpha(raster);
}

static inline void store_pixel(uint32_t *pixel, Color color) {
  v128_t channels = wasm_i64x2_splat(color);
  wasm_v128_store32_lane(pixel, wasm_u8x16_narrow_i16x8(channels, channels), 0);
}

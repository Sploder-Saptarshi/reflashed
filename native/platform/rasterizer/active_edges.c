/* From edges to runs. CRaster_PaintActive walks the edges that cross a sub-scanline from left to right, and
   keeps the list of the fills that are visible between them. Where that list changes a slab ends, and its
   fills go into the runs of the row of pixels, which paint_runs.c draws once all sub-scanlines are in.

   Replaces AIR's functions (native/retarget/ir-patches.txt), with the same results. AIR's copied all 384
   bytes of a run's fills to split it, which is a call in wasm. */
#include "../threads/helpers.h"
#include "edge_step.h"
#include "sound_meanwhile.h"

char *RRunAllocator_AllocBlock(RunAllocator *);
void air_orig_PaintSlab(Raster *, int x);

/* Slabs */

static inline Run *new_run(Raster *raster) {
  RunAllocator *allocator = raster->run_allocator;
  if (allocator->used < allocator->count) {
    return (Run *)(allocator->block + allocator->run_size * allocator->used++);
  }
  return (Run *)RRunAllocator_AllocBlock(allocator);
}

/* A new run after this one, which now ends at x. 0: out of memory */
static inline Run *split_run(Raster *raster, Run *run, int x) {
  Run *rest = new_run(raster);
  if (!rest) {
    return 0;
  }
  rest->next = run->next;
  rest->end = run->end;
  rest->depth = run->depth;
  rest->varies = run->varies;
  rest->differs = run->differs;
  rest->see_through = run->see_through;
  rest->blends = run->blends;
  __builtin_memcpy(rest->fill_count, run->fill_count, sizeof run->fill_count);
  for (int level = 0; level < run->depth; level++) {
    rest->fills[level][0] = run->fills[level][0];
    if (run->see_through) {
      for (int i = 1; i < run->fill_count[level]; i++) {
        rest->fills[level][i] = run->fills[level][i];
      }
    }
  }
  rest->start = x;
  run->end = x;
  run->next = rest;
  return rest;
}

static inline int is_masked_away(Fill *fill) {
  if (!fill->clip) {
    return 0;
  }
  if (fill->type == FILL_CLIP) {
    return 1;
  }
  for (Fill *clip = fill->clip; clip != LAST_CLIP; clip = clip->clip) {
    if (!clip->visible) {
      return 1;
    }
  }
  return 0;
}

/* Gives the run one more sub-scanline: the visible fills, down to the first that covers the rest */
static inline void add_sub_scanline(Raster *raster, Run *run) {
  Fill **fills = run->fills[run->depth], **first = run->fills[0];
  int most = raster->top_fill->raster->most_fills;
  int count = 0;
  for (Fill *fill = raster->top_fill; fill; fill = fill->next) {
    if (count >= most) {
      count--;
    }
    if (is_masked_away(fill)) {
      continue;
    }
    fills[count] = fill;
    if (first[count] != fill) {
      run->differs = 1;
    }
    if (fill->type != FILL_SOLID) {
      run->varies = 1;
    }
    count++;
    if (!fill->transparency) {
      break;
    }
    if (fill->type == FILL_OF_SURFACE || fill->blend) {
      run->blends = run->varies = 1;
    }
    run->see_through = 1;
  }
  if (!count) {
    return;
  }
  run->fill_count[run->depth++] = count;
  if (count != run->fill_count[0]) {
    run->differs = 1;
  }
}

/* A run that ends where a slab starts leaves an empty one behind. Over the surface's own pixels that draws
   nothing, but it asks its fills for their colour there, and gradients and bitmaps keep the answer for the
   pixel's other runs (at times one off in their alpha). So only a row that has nothing but solid fills can do
   without: 1 for those, else 0. */
static int skips_empty_runs[THREAD_COUNT];

static inline int has_only_solid_fills(Raster *raster) {
  for (Edge *edge = raster->edges; edge; edge = edge->next) {
    if ((edge->left && edge->left->type != FILL_SOLID) || (edge->right && edge->right->type != FILL_SOLID)) {
      return 0;
    }
  }
  int y = raster->y - raster->first_y, end = y + raster->antialias;
  if (end > raster->end_y) {
    end = raster->end_y;
  }
  while (++y < end) {
    for (WaitingEdge *edge = raster->waiting_edges[y]; edge; edge = edge->next) {
      for (int side = 0; side < 2; side++) {
        if (edge->fills[side] && edge->fills[side]->type != FILL_SOLID) {
          return 0;
        }
      }
    }
  }
  return 1;
}

/* Ends the slab at x: the visible fills go into the runs from its start up to there */
static inline void end_slab(Raster *raster, int x) {
  if (raster->antialias == 1) {
    air_orig_PaintSlab(raster, x);
    return;
  }
  int start = raster->slab_start;
  raster->slab_start = x;
  if (!raster->top_fill) {
    return;
  }
  Run *run = raster->current_run;
  if (!run || run->start >= x) {
    return;
  }

  while (run->end < start + skips_empty_runs[helper_index()]) {
    run = run->next;
    if (!run) {
      raster->current_run = 0;
      return;
    }
  }
  if (run->start < start) {
    run = split_run(raster, run, start);
  }
  for (; run && run->start < x; run = run->next) {
    if (run->end > x) {
      Run *rest = split_run(raster, run, x);
      add_sub_scanline(raster, run);
      run = rest;
      break;
    }
    add_sub_scanline(raster, run);
  }
  raster->current_run = run;
}

void CRaster_PaintSlab(Raster *raster, int x) {
  end_slab(raster, x);
}

/* The visible fills. A change that something above hides does not end the slab */

static inline int covers_below(Fill *fill) {
  return !fill->transparency && !fill->clip && !fill->blend;
}

static inline void show_fill(Raster *raster, Fill *fill, int x) {
  Fill *above = raster->top_fill, *bottom = raster->bottom_fill;
  Fill **link; /* what is to point to the fill */
  int is_hidden = 0;
  if (bottom && fill->order <= bottom->order) {
    for (; above; above = above->next) {
      if (covers_below(above)) {
        is_hidden = 1;
        break;
      }
    }
    link = &bottom->next;
  } else {
    link = &raster->top_fill;
    for (; above && fill->order < above->order; above = *link) {
      if (covers_below(above)) {
        is_hidden = 1;
        break;
      }
      link = &above->next;
    }
    if (fill->hint && (fill->hint->next || fill->hint->previous)) {
      link = &fill->hint->next;
    }
    while (*link && fill->order < (*link)->order) {
      link = &(*link)->next;
    }
  }
  if (!is_hidden) {
    end_slab(raster, x);
  }

  Fill *below = *link;
  if (!below) {
    fill->next = 0;
    fill->previous = raster->bottom_fill;
    if (raster->bottom_fill) {
      raster->bottom_fill->next = fill;
    }
    raster->bottom_fill = fill;
  } else if (below != fill) {
    fill->next = below;
    fill->previous = below->previous;
    below->previous = fill;
  }
  *link = fill;
  fill->hint = fill->previous;
}

static inline void hide_fill(Raster *raster, Fill *fill, int x) {
  Fill *above = raster->top_fill;
  while (above && above != fill && !covers_below(above)) {
    above = above->next;
  }
  if (!above || above == fill) {
    end_slab(raster, x);
  }

  *(fill->previous ? &fill->previous->next : &raster->top_fill) = fill->next;
  *(fill->next ? &fill->next->previous : &raster->bottom_fill) = fill->previous;
  fill->next = fill->previous = 0;
}

static inline void toggle_fill(Raster *raster, Fill *fill, int x) {
  if (fill->visible) {
    hide_fill(raster, fill, x);
    fill->visible = 0;
  } else {
    show_fill(raster, fill, x);
    fill->visible = 1;
  }
}

static inline void wind_fill(Raster *raster, Fill *fill, int winding, int x) {
  if (!fill->visible) {
    show_fill(raster, fill, x);
    fill->visible += winding;
    return;
  }
  uint8_t visible = fill->visible + winding;
  if (!visible) {
    hide_fill(raster, fill, x);
  }
  fill->visible = visible;
}

static inline void hide_all_fills(Raster *raster) {
  for (Fill *fill = raster->top_fill, *next; fill; fill = next) {
    next = fill->next;
    fill->visible = 0;
    fill->previous = fill->next = 0;
  }
  raster->top_fill = raster->bottom_fill = 0;
}

/* Edges */

static inline void remove_edge(Raster *raster, Edge *edge) {
  raster->edges_of_type[edge->type]--;
  if (edge->previous) {
    edge->previous->next = edge->next;
  } else if (raster->edges == edge) {
    raster->edges = edge->next;
  }
  if (edge->next) {
    edge->next->previous = edge->previous;
  }
  edge->previous = edge->next = 0;
}

/* Before the first sub-scanline of a row of pixels: one run, all along it */
static inline int start_runs(Raster *raster) {
  Run *run = raster->runs = new_run(raster);
  if (!run) {
    return 0;
  }
  __builtin_memset(run, 0, __builtin_offsetof(Run, fills));
  run->start = raster->start_x;
  run->end = raster->end_x;
  skips_empty_runs[helper_index()] = raster->shows_surface && has_only_solid_fills(raster);
  return 1;
}

/* On to the next sub-scanline */
static inline void step_or_remove_edge(Raster *raster, Edge *edge, int next_y) {
  if (edge->end_y > next_y) {
    step_edge(raster, edge, next_y);
  } else {
    remove_edge(raster, edge);
  }
}

/* Through a sub-scanline from left to right, and every edge on to the next one */
static inline void take_edges(Raster *raster, int next_y) {
  hide_all_fills(raster);
  for (Edge *edge = raster->edges, *next; edge; edge = next) {
    if (edge->rule == RULE_TWO_FILLS) {
      toggle_fill(raster, edge->left, edge->x);
      toggle_fill(raster, edge->right, edge->x);
    } else if (edge->rule == RULE_EVEN_ODD) {
      toggle_fill(raster, edge->left, edge->x);
    } else {
      wind_fill(raster, edge->left, edge->winding, edge->x);
    }

    next = edge->next;
    step_or_remove_edge(raster, edge, next_y);
  }
  hide_all_fills(raster);
}

void CRaster_PaintActive(Raster *raster) {
  int next_y = raster->y + 1;
  sound_after_sub_scanline();
  if (raster->antialias == 1) {
    CRaster_SetYCoord(raster, raster->y);
  } else {
    if (!raster->runs && !start_runs(raster)) {
      return;
    }
    raster->current_run = raster->runs;
  }

  take_edges(raster, next_y);
}

#ifdef REFLASHED_THREADS

/* Bands. A thread that paints a part of the picture (threads/helpers.h) needs the edges as they are at its
   first row. AIR sets them up right there. But where a curve is, and which of two edges in the same place
   comes first, depends on all the steps since its first row: one thread and several would paint different
   pixels where the bands meet. So this takes every edge through the rows above as PaintBitsThread does.
   Which fills are visible there doesn't matter: every sub-scanline begins with none. */

void CRaster_AddActive(Raster *, int y);
void CRaster_SortActive(Raster *);
void air_orig_PaintBitsThread(Raster *, int first_y, int start_y, int end_y);

/* PixelPaintActive's: edges that are upright and on the sides of pixels do not move */
static void drop_edges(Raster *raster, int end) {
  for (Edge *edge = raster->edges, *next; edge; edge = next) {
    next = edge->next;
    if (edge->end_y <= end) {
      remove_edge(raster, edge);
    }
  }
}

enum { EDGES_ON_PIXELS = 1, OTHER_EDGES = 2 }; /* of edges_of_type */

static void walk_to(Raster *raster, int first_y, int start_y) {
  int scale = raster->antialias;
  raster->y = first_y;
  raster->edges_moved = 1;
  while (raster->y < start_y) {
    CRaster_AddActive(raster, raster->y);
    if (scale > 1 && scale < 5 && !raster->edges_of_type[OTHER_EDGES]) {
      int row = raster->y - raster->first_y + 1;
      while (row < raster->end_y && !raster->waiting_edges[row]) {
        row++;
      }
      int end = row + raster->first_y;
      end = (end < start_y ? end : start_y) & -scale;
      if (end > raster->y) {
        CRaster_SortActive(raster);
        if (raster->edges_of_type[EDGES_ON_PIXELS]) {
          for (; raster->y < end; raster->y += scale) {
            drop_edges(raster, raster->y + scale);
          }
        } else {
          drop_edges(raster, end);
          raster->y = end;
        }
        continue;
      }
    }
    for (int left = scale;; raster->y++, CRaster_AddActive(raster, raster->y)) {
      CRaster_SortActive(raster);
      for (Edge *edge = raster->edges, *next; edge; edge = next) {
        next = edge->next;
        step_or_remove_edge(raster, edge, raster->y + 1);
      }
      if (!--left) {
        break;
      }
    }
    raster->y++;
  }
}

void CRaster_PaintBitsThread(Raster *raster, int first_y, int start_y, int end_y) {
  if (first_y < start_y) {
    walk_to(raster, first_y, start_y);
    start_y = raster->y; /* one thread's row of pixels need not begin on a pixel's first sub-scanline */
  }
  air_orig_PaintBitsThread(raster, start_y, start_y, end_y);
}

#endif

/* Whether several threads may paint a picture (threads/helpers.h), each a band of it: only if that gives the
   pixels that one thread would. active_edges.c has the edges where the bands meet. */
#include "../threads/helpers.h"

#ifdef REFLASHED_THREADS

#  include "../fields.h"
#  include "raster.h"

/* A movie with a Pixel Bender program (shaders/instance.cpp) may paint with it. That is a wasm module of its
   own, in the table of functions of the page's thread alone */
int reflashed_has_shaders;

/* Text whose glyphs AIR draws from distance fields is one fill with all of them (RDensityInfo). */

typedef struct { /* RDensityInfoGlyph */
  int left, right, top, bottom;
} Glyph;

typedef struct { /* RDensityInfoSortr */
  int unused;
  Glyph *glyph;
} SortedGlyph;

#  define FILL_INFO 80 /* RColor: its RDensityInfo, RColorBMInfo or RColor3dInfo */
#  define TEXT_COUNT 24
#  define TEXT_BY_TOP 36

static inline int is_text(const Fill *fill) {
  return fill->type == FILL_OF_SURFACE || fill->type == FILL_OF_GLYPHS;
}

enum { SLOT_BITS = 8, SLOTS = 1 << SLOT_BITS, TRIES = 8 };

/* Whether glyphs with the same columns meet in a row. AIR sorts the glyphs of a row by their columns, with a
   quicksort: which of two in the same place is drawn first depends on what else is in its list, and that on
   the first row the list was for, so on where a band begins */
static int has_glyphs_in_one_place(const Fill *text) {
  const char *info = FIELD(text, FILL_INFO, const char *);
  const int count = FIELD(info, TEXT_COUNT, int);
  const SortedGlyph *sorted = FIELD(info, TEXT_BY_TOP, const SortedGlyph *);

  struct {
    uint32_t columns;
    int bottom;
  } slots[SLOTS + TRIES];

  for (int i = 0; i < SLOTS + TRIES; i++) {
    slots[i].bottom = INT32_MIN;
  }

  int last_top = INT32_MIN;
  for (int i = 0; i < count; i++) {
    const Glyph *glyph = sorted[i].glyph;
    if (glyph->top < last_top) {
      return 1; /* not sorted yet: it cannot be said */
    }
    last_top = glyph->top;

    const uint32_t columns = (uint32_t)glyph->left << 16 | (glyph->right & 0xffff);
    int place = -1;
    for (int slot = columns * 0x9e3779b1u >> (32 - SLOT_BITS), end = slot + TRIES; slot < end; slot++) {
      if (slots[slot].bottom < glyph->top) {
        place = slot;
      } else if (slots[slot].columns == columns) {
        return 1;
      }
    }
    if (place < 0) {
      return 1; /* no room to remember it */
    }
    slots[place].columns = columns;
    slots[place].bottom = glyph->bottom;
  }
  return 0;
}

#  define INFO_BITMAP 4
#  define BITMAP_HEIGHT 48 /* SBitmapCore */

void SBitmapCore_LockBits(void *bitmap, _Bool all);
void SBitmapCore_UnlockBits(void *bitmap);
char *SBitmapCore_GetBMBaseAddr(void *bitmap);

/* BitmapData.draw can paint a bitmap with a shape or Bitmap that shows the same bitmap. Then what is read
   has partly been painted over already, from the top */
static int reads_its_surface(const Raster *raster, const Fill *fill) {
  if (fill->type != FILL_BITMAP && fill->type != FILL_BITMAP_3D) {
    return 0;
  }
  const char *info = FIELD(fill, FILL_INFO, const char *);
  void *bitmap = info ? FIELD(info, INFO_BITMAP, void *) : 0;
  if (!bitmap || FIELD(bitmap, BITMAP_HEIGHT, int) != raster->height) {
    return 0;
  }
  SBitmapCore_LockBits(bitmap, 0); /* as painting it will */
  const char *pixels = SBitmapCore_GetBMBaseAddr(bitmap);
  SBitmapCore_UnlockBits(bitmap);
  return pixels == raster->surface;
}

/* The order of the rows matters to it */
static int needs_one_thread(const Raster *raster, const Fill *fill) {
  return is_text(fill) ? has_glyphs_in_one_place(fill) : reads_its_surface(raster, fill);
}

static int has_fill_for_one_thread(const Raster *raster) {
  const Fill *known = 0;
  for (int y = 0; y < raster->end_y; y++) {
    for (const WaitingEdge *edge = raster->waiting_edges[y]; edge; edge = edge->next) {
      for (int side = 0; side < 2; side++) {
        const Fill *fill = edge->fills[side];
        if (fill && fill != known) {
          if (needs_one_thread(raster, fill)) {
            return 1;
          }
          known = fill;
        }
      }
    }
  }
  return 0;
}

/* PaintBits makes bands of whole pixels, but from the clip's first row on: they could meet inside of a pixel
 */
static int begins_inside_pixel(const Raster *raster) {
  const int scale = raster->antialias;
  return raster->first_y > (raster->shape_top & -scale) && (raster->first_y & (scale - 1));
}

_Bool reflashed_may_paint_in_bands(Raster *raster) {
  return reflashed_processors() > 1 && !reflashed_has_shaders && !begins_inside_pixel(raster) &&
         raster->waiting_edges && !has_fill_for_one_thread(raster);
}

#endif

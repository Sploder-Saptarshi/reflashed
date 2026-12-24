// What the bitmap filters read and write (AIR's module bmpfilters).
#pragma once
#include <stdint.h>

typedef struct {
  int left, right, top, bottom;
} SRect;

enum { PLAIN_CANVAS = 1, PREMULTIPLIED_CANVAS = 2 };  // plain: opaque, or alpha beside the colours

typedef struct Canvas Canvas;

struct Canvas {
  _Bool (*const *methods)(Canvas *);
  int field_4;
  int height[2], width[2], type[2];
};

enum { CANVAS_LOCK = 5 };  // a method

// Where the area begins; NULL if there is nothing
char *CalcStartOffset(Canvas *canvas, const SRect *area, int *stride);

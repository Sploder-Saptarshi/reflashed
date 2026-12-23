/* Fills with blend modes, prepared for a row of pixels (blend_steps.c). */
#pragma once
#include "raster.h"

typedef struct {
  int mode;
  Color color;
} BlendStep;

/* Colours to blend one after another with a pixel: with what is on the surface, or `color` if one covers that
 */
typedef struct {
  int count;
  int covers_surface;
  Color color; /* then all is done already */
  BlendStep steps[MOST_FILLS];
} BlendSteps;

/* AIR rounds pixels at the edges of shapes and those within them differently */
typedef struct {
  BlendSteps for_pixels, for_spans;
} BlendPlan;

/* The steps for these fills, or 0 if it takes AIR's code. They are kept until the next new_blend_row() */
const BlendPlan *blend_plan(Raster *, Fill **fills, int count);
void new_blend_row(void);

Color blend_pixel(const BlendSteps *, Color surface);
void blend_span(Raster *, int first_pixel, int end_pixel, const BlendSteps *);

/* Moves an edge to the next sub-scanline. A curve is a row of short steps: "steep" ones, whose steps are
   longer than a sub-scanline, are interpolated between two. The arithmetic is AIR's, bit for bit. */
#pragma once
#include "raster.h"

static inline int round_fixed(int value) {
  return (int)((uint32_t)value + 0x8000) >> 16;
}

static inline int round_real(float value) {
  return (int)__builtin_rintf(value);
}

static inline int step_curve(Edge *edge, int y) {
  int x = edge->at.fixed.x, at_y = edge->at.fixed.y;
  int dx = edge->at.fixed.dx, dy = edge->at.fixed.dy;
  int steps = edge->steps;
  while (steps > -1 && at_y < y) {
    at_y += dy >> 8;
    dy += edge->at.fixed.ddy;
    x += dx >> 8;
    dx += edge->at.fixed.ddx;
    steps--;
  }
  edge->at.fixed.x = x;
  edge->at.fixed.y = at_y;
  edge->at.fixed.dx = dx;
  edge->at.fixed.dy = dy;
  edge->steps = steps;
  return round_fixed(x);
}

/* factor * dx / dy in 16.16, rounded */
static inline uint32_t scale_fixed(int factor, int dx, int dy) {
  if (!dy) {
    return 0;
  }
  int64_t product = (int64_t)factor * dx;
  int numerator = (int)((product >> 16) + (product >> 15 & 1));
  if (!numerator) {
    return 0;
  }
  int64_t doubled = ((int64_t)numerator << 17) / dy;
  int64_t quotient = doubled >> 1;
  int round = doubled & 1;
  if (doubled > UINT32_MAX) {
    return (uint32_t)INT32_MAX + round;
  }
  int clamped = quotient > INT32_MIN ? (int)quotient : INT32_MIN;
  return (uint32_t)clamped + (uint32_t)(clamped < 0 ? -round : round);
}

static inline int step_steep_curve(Edge *edge, int y) {
  int old_x = edge->at.fixed.x, old_y = edge->at.fixed.y;
  int x = old_x, at_y = old_y;
  while (y > at_y && edge->steps > -1) {
    at_y += edge->at.fixed.dy >> 8;
    edge->at.fixed.dy += edge->at.fixed.ddy;
    x += edge->at.fixed.dx >> 8;
    edge->at.fixed.dx += edge->at.fixed.ddx;
    edge->steps--;
  }
  edge->at.fixed.x = x;
  edge->at.fixed.y = at_y;
  return round_fixed((int)((uint32_t)x + scale_fixed(y - at_y, x - old_x, at_y - old_y)));
}

static inline int step_curve_float(Edge *edge, float y) {
  float x = edge->at.real.x, at_y = edge->at.real.y;
  float dx = edge->at.real.dx, dy = edge->at.real.dy;
  int steps = edge->steps;
  while (steps > -1 && at_y < y) {
    at_y = dy + at_y;
    dy = edge->at.real.ddy + dy;
    x = dx + x;
    dx = edge->at.real.ddx + dx;
    steps--;
  }
  edge->at.real.x = x;
  edge->at.real.y = at_y;
  edge->at.real.dx = dx;
  edge->at.real.dy = dy;
  edge->steps = steps;
  return round_real(x);
}

static inline int step_steep_curve_float(Edge *edge, float y) {
  float old_x = edge->at.real.x, old_y = edge->at.real.y;
  float x = old_x, at_y = old_y;
  while (at_y < y && edge->steps > -1) {
    at_y += edge->at.real.dy;
    edge->at.real.dy += edge->at.real.ddy;
    x += edge->at.real.dx;
    edge->at.real.dx += edge->at.real.ddx;
    edge->steps--;
  }
  edge->at.real.x = x;
  edge->at.real.y = at_y;
  float dy = at_y - old_y;
  return round_real(dy != 0 ? x + (x - old_x) * (y - at_y) / dy : x);
}

static inline void step_edge(Raster *raster, Edge *edge, int y) {
  int old_x = edge->x;
  int is_line = 0;
  switch (edge->kind) {
  case EDGE_LINE:
    edge->at.fixed.x += edge->at.fixed.dx;
    edge->x = round_fixed(edge->at.fixed.x);
    is_line = 1;
    break;
  case EDGE_LINE_FLOAT:
    edge->x = round_real(edge->at.real.x + edge->at.real.dx * ((float)y - edge->at.real.y));
    is_line = 1;
    break;
  case EDGE_CURVE: edge->x = step_curve(edge, (int)((uint32_t)y << 16)); break;
  case EDGE_STEEP_CURVE: edge->x = step_steep_curve(edge, (int)((uint32_t)y << 16)); break;
  case EDGE_CURVE_FLOAT: edge->x = step_curve_float(edge, (float)y); break;
  case EDGE_STEEP_CURVE_FLOAT: edge->x = step_steep_curve_float(edge, (float)y); break;
  default: return;
  }
  if (!is_line || edge->x != old_x) {
    raster->edges_moved = 1;
  }
}

/* CRaster::BltCodecto32: a span of software video drawn from the decoder's YUV planes, scaled horizontally.
 * Same as AIR's, but for what desktop Flash's SIMD code does differently (checked against the projector): the
 * averages of the halving steps round up, also only in fours, and pixels interpolated four at a time take the
 * next pixel as the right one and the 16 bit fraction as a signed number, so that from half way on they
 * extrapolate from the left one. */
#include <stdint.h>
#include "../../air-names.h"

typedef struct {
  int32_t x, y;
} point;

typedef struct {
  uint8_t *color;
  void *bitmap;
  int32_t dx, dy;
  void **video;
} blt; /* RColor, SBitmapCore, VideoDecompressor */

int VideoDecompressor_BlitTo32(void *v, int x, int y, int n, uint32_t *out);
int VideoDecompressor_BlitTo32Single(void *v, int x, int y, uint32_t *out);
void *VideoDecompressor_BlitBuffer(void *v, int bytes, int slot);
int VideoDecompressor_BlitNewLine(void *v, int key, int n, int slot);

static inline uint8_t mix(int a, int b, int f) {
  a += ((b - a) * f) >> 16;
  return a < 0 ? 0 : a > 255 ? 255 : a;
}

void CRaster_BltCodecto32(const blt *b, point *p, int n, uint32_t *out) {
  if (b->dy || b->dx < 0) {
    for (int i = 0; i < n; i++, p->x += b->dx, p->y += b->dy) {
      VideoDecompressor_BlitTo32Single(*b->video, p->x >> 16, p->y >> 16, out + i);
    }
    return;
  }
  int x = p->x, x0 = x >> 16, step = b->dx, end = x + n * step;
  p->x = end;
  if (end >> 16 == x0 + n) {
    VideoDecompressor_BlitTo32(*b->video, x, p->y, n, out);
    return;
  }
  int m = ((end + 65535) >> 16) - x0, slot = *(int *)(*(uint8_t **)(b->color + 20) + 332);
  uint8_t *line = VideoDecompressor_BlitBuffer(*b->video, m * 8, slot), *o = (uint8_t *)out;
  if (VideoDecompressor_BlitNewLine(*b->video, (x & -65536) | (uint32_t)p->y >> 16, m, slot)) {
    VideoDecompressor_BlitTo32(*b->video, x, p->y, m, (uint32_t *)line);
  }
  while (n * 2 <= m) { /* half size and less: average pairs first */
    m /= 2;
    step /= 2;
    uint8_t *d = m == n ? o : line;
    for (int i = 0; i < m; i++) {
      for (int c = 0; c < 4; c++) {
        d[i * 4 + c] = (line[i * 8 + c] + line[i * 8 + 4 + c] + (i < (m & ~3))) >> 1;
      }
    }
    if (m == n) {
      return;
    }
  }
  for (int i = 0; i < n; i++, x += step, o += 4) {
    int l = (x >> 16) - x0, r = i < (n & ~3) ? l + 1 : ((x + step) >> 16) - x0,
        f = i < (n & ~3) ? (int16_t)x : x & 0xffff;
    if (r >= m) {
      r = m - 1; /* Flash reads whatever the buffer holds */
    }
    for (int c = 0; c < 4; c++) {
      o[c] = mix(line[l * 4 + c], line[r * 4 + c], f);
    }
  }
}

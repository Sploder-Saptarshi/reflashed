/* The Sorenson H.263 decoder's deblocking filter (H.263 annex J, run after the picture is decoded, on a copy
 * unless the picture is disposable). Desktop Flash Player has it; AIR for iOS keeps the switches
 * (Video.deblocking, the flag in the picture header, the macroblock quantisers) but not the filter. */
#include <stdint.h>

typedef struct {
  int32_t width, height, mbs, frames;
  void *fifo;
  int32_t w, h;
  void *coef;
  const int32_t *quant;
  void *mv;
  int32_t cur;
  uint8_t *plane[2][3];
  int32_t ystride, uvstride, method;
} decoder; /* DecodeInstance_t */

typedef struct {
  uint8_t tr;
  int32_t w, h, mbw, mbh, type, deblock, quant, version;
} picture; /* Picture_t */

static const uint8_t strength[32] = {0, 1, 1, 2, 2, 3, 3, 4,  4,  4,  5,  5,  6,  6,  7,  7,
                                     7, 8, 8, 8, 9, 9, 9, 10, 10, 10, 11, 11, 11, 12, 12, 12};

static inline int iabs(int v) {
  return v < 0 ? -v : v;
}

static inline int max0(int v) {
  return v > 0 ? v : 0;
}

static inline uint8_t clip(int v) {
  return v < 0 ? 0 : v > 255 ? 255 : v;
}

/* n pixels along an edge; the edge lies between p[0] and p[step] */
static void edge(uint8_t *p, int along, int step, int n, int s) {
  for (; n--; p += along) {
    int ad = p[-step] - p[2 * step], d = ad + 4 * (p[step] - p[0]), a = iabs(d) >> 3;
    int d1 = max0(a - 2 * max0(a - s)), d2 = iabs(ad) >> 2;
    if (d2 > d1 >> 1) {
      d2 = d1 >> 1;
    }
    if (d < 0) {
      d1 = -d1;
    }
    if (ad < 0) {
      d2 = -d2;
    }
    p[-step] -= d2;
    p[2 * step] += d2;
    p[0] = clip(p[0] + d1);
    p[step] = clip(p[step] - d1);
  }
}

/* returns the index of the picture to show */
int reflashed_h263_post(decoder *d, const picture *p) {
  int cur = d->cur;
  if (!(d->method == 2 || (d->method == 0 && p->deblock))) {
    return cur;
  }
  int show = p->type == 2 ? cur : cur ^ 1, W = d->width / 16, H = d->height / 16;
  int ys = d->ystride, cs = d->uvstride;
  uint8_t **o = d->plane[show];
  if (show != cur) {
    __builtin_memcpy(o[0], d->plane[cur][0], ys * d->height);
    __builtin_memcpy(o[1], d->plane[cur][1], cs * (d->height / 2));
    __builtin_memcpy(o[2], d->plane[cur][2], cs * (d->height / 2));
  }
  const int32_t *q = d->quant;
  /* horizontal edges: the middle of each macroblock with its own strength, its lower edge and chroma with the
   * one below's */
  for (int r = 0; r < H - 1; r++) {
    for (int c = 0; c < W; c++) { /* the x86 player leaves out the last row's middle edge */
      uint8_t *y = o[0] + (16 * r + 7) * ys + 16 * c;
      edge(y, 1, ys, 16, strength[q[r * W + c]]);
      int s = strength[q[(r + 1) * W + c]];
      edge(y + 8 * ys, 1, ys, 16, s);
      edge(o[1] + (8 * r + 7) * cs + 8 * c, 1, cs, 8, s);
      edge(o[2] + (8 * r + 7) * cs + 8 * c, 1, cs, 8, s);
    }
  }
  for (int c = 0; c < W; c++) {
    for (int r = 0; r < H; r++) {
      uint8_t *y = o[0] + 16 * r * ys + 16 * c + 7;
      edge(y, ys, 1, 16, strength[q[r * W + c]]);
      if (c == W - 1) {
        continue;
      }
      int s = strength[q[r * W + c + 1]];
      edge(y + 8, ys, 1, 16, s);
      edge(o[1] + 8 * r * cs + 8 * c + 7, cs, 1, 8, s);
      edge(o[2] + 8 * r * cs + 8 * c + 7, cs, 1, 8, s);
    }
  }
  return show;
}

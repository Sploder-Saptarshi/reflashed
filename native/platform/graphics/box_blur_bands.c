/* BlurFilter::DoSimpleBlur: both passes, by way of a turned picture as big as the whole. For big pictures (a
 * blurred background can have 40 million pixels) that one is made a band of columns at a time: the blur of a
 * column needs no more than its neighbours within reach, and the sums are whole numbers, so the pixels are
 * the same. reflashed_blur_temp gives the filter a token block in place of the big one, the call across is
 * only noted, and the call down does the work of both. */
#include "box_blur.h"

#define BIG_TEMP (8u << 20)
void *FixedMalloc_OutOfLineAlloc(void *heap, unsigned long n, int opts);

/* what the call across was given */
static struct {
  uint8_t *src;
  int stride;
  double blur;
  int quality;
  void *token;
} across;

void *reflashed_blur_temp(void *heap, unsigned long n, int opts) {
  void *p = FixedMalloc_OutOfLineAlloc(heap, n > BIG_TEMP ? 16 : n, opts);
  across.token = n > BIG_TEMP ? p : 0;
  return p;
}

static void blur_down(uint8_t *dst, int dst_stride, uint32_t h, uint32_t w, double blur, int quality);

/* both of its calls: across from the picture into the turned one, and from there down into the result */
void reflashed_blur_pass(uint8_t *src, int src_stride, uint8_t *dst, int dst_stride, uint32_t w, uint32_t h,
                         double blur, int quality) {
  if (across.token && dst == across.token) {
    across.src = src;
    across.stride = src_stride;
    across.blur = blur;
    across.quality = quality;
  } else if (across.token && src == across.token) {
    blur_down(dst, dst_stride, w, h, blur, quality);
  } else {
    BoxBlurPass(src, src_stride, dst, dst_stride, w, h, blur, quality);
  }
}

static void blur_down(uint8_t *dst, int dst_stride, uint32_t h, uint32_t w, double blur, int quality) {
  uint8_t *src = across.src;
  int src_stride = across.stride;
  across.token = 0;
  if (!w || !h || quality <= 0 || across.quality <= 0) {
    return;
  }
  BlurParams p;
  _Bool on = getBlurParams(across.blur, (int)w, &p);
  uint32_t reach = on ? p.radius * (uint32_t)quality : 0, band = reach * 4 > 1024 ? reach * 4 : 1024;
  _Bool whole = (on && (!p.radius || p.middle != w - 2 * p.radius)) || band >= w,
        overlap = src < dst + (size_t)dst_stride * h && dst < src + (size_t)src_stride * h;
  /* onto itself (the usual case): a band is read from a copy, which keeps the columns that the band before
   * it has overwritten */
  _Bool in_place = overlap && src == dst && src_stride == dst_stride;
  if (overlap && !in_place) {
    whole = 1;
  }
  if (whole) {
    band = w;
    in_place = 0;
  }
  uint32_t widest = (band + 2 * reach < w ? band + 2 * reach : w) + 16, copy_left = 0,
           copy_right = 0; /* the copy holds columns copy_left to copy_right */
  uint8_t *turned = malloc((size_t)widest * 4 * h * (in_place ? 2 : 1)),
          *copy = turned + (size_t)widest * 4 * h;
  if (!turned) {
    return;
  }
  for (uint32_t x = 0; x < w; x += band) {
    uint32_t end = w - x > band ? x + band : w, left = !whole && x > reach ? (x - reach) & ~3u : 0,
             right = w - end > reach ? end + reach : w;
    if (!whole && on && right - left < 2 * p.radius + 8) {
      left = right - 2 * p.radius - 8; /* the window must fit (band >= w otherwise) */
    }
    BlurParams cropped = p;
    if (on) {
      cropped.middle = p.middle - (w - (right - left));
    }
    const uint8_t *from = src + 4 * (size_t)left;
    int from_stride = src_stride;
    if (in_place) {
      from_stride = (int)(4 * widest);
      uint32_t kept = copy_right > left ? copy_right : left; /* up to here the copy has the columns */
      for (uint32_t y = 0; y < h; y++) {
        uint8_t *row = copy + (size_t)y * from_stride;
        if (kept > left) {
          __builtin_memmove(row, row + 4 * (size_t)(left - copy_left), 4 * (size_t)(kept - left));
        }
        __builtin_memcpy(row + 4 * (size_t)(kept - left), src + (size_t)y * src_stride + 4 * (size_t)kept,
                         4 * (size_t)(right - kept));
      }
      copy_left = left;
      copy_right = right;
      from = copy;
    }
    reflashed_box_blur(from, from_stride, turned, (int)(4 * h), right - left, h, cropped, on, quality);
    BoxBlurPass(turned + (size_t)(x - left) * 4 * h, (int)(4 * h), dst + 4 * (size_t)x, dst_stride, h,
                end - x, blur, quality);
  }
  free(turned);
}

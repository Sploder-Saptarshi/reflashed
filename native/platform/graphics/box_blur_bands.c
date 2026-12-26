// BlurFilter::DoSimpleBlur: both passes, by way of a turned picture as big as the whole. For big pictures (a
// blurred background can have 40 million pixels) that one is made a band of columns at a time: the blur of a
// column needs no more than its neighbours within reach, and the sums are whole numbers, so the pixels are
// the same. reflashed_blur_temp gives the filter a token block in place of the big one, the call across is
// only noted, and the call down does the work of both.
#include "../threads/helpers.h"
#include "box_blur.h"

enum { BIG_TURNED_PICTURE = 8 << 20, TOKEN_SIZE = 16, LEAST_BAND = 1024 };

void *FixedMalloc_OutOfLineAlloc(void *heap, unsigned long size, int options);

// What a thread's last call across was given
typedef struct {
  uint8_t *source;
  int stride;
  double blur;
  int quality;
  void *token;
} Across;

static Across across_of[THREAD_COUNT];

void *reflashed_blur_temp(void *heap, unsigned long size, int options) {
  _Bool is_big = size > BIG_TURNED_PICTURE;
  Across *across = &across_of[helper_index()];
  void *turned = FixedMalloc_OutOfLineAlloc(heap, is_big ? TOKEN_SIZE : size, options);
  across->token = is_big ? turned : NULL;
  return turned;
}

static inline uint32_t smaller(uint32_t a, uint32_t b) {
  return a < b ? a : b;
}

// ---- Reading a band of a picture that is being overwritten: from a copy, which keeps the columns that the
// band before it has overwritten

typedef struct {
  uint8_t *pixels;
  int stride;
  uint32_t left, right;  // the columns it holds
} BandCopy;

static void copy_band(BandCopy *copy, const uint8_t *source, int stride, uint32_t height, uint32_t left,
                      uint32_t right) {
  const uint32_t kept_right = copy->right > left ? copy->right : left;
  for (uint32_t y = 0; y < height; y++) {
    uint8_t *row = copy->pixels + (size_t)y * copy->stride;
    if (kept_right > left) {
      __builtin_memmove(row, row + 4 * (size_t)(left - copy->left), 4 * (size_t)(kept_right - left));
    }
    __builtin_memcpy(row + 4 * (size_t)(kept_right - left),
                     source + (size_t)y * stride + 4 * (size_t)kept_right, 4 * (size_t)(right - kept_right));
  }
  copy->left = left;
  copy->right = right;
}

// ---- Both passes

static void blur_down(uint8_t *output, int output_stride, uint32_t height, uint32_t width, double blur,
                      int quality) {
  Across *across = &across_of[helper_index()];
  const uint8_t *source = across->source;
  const int source_stride = across->stride;
  across->token = NULL;
  if (!width || !height || quality <= 0 || across->quality <= 0) {
    return;
  }
  BlurParams params;
  const _Bool blurs = getBlurParams(across->blur, (int)width, &params);
  const uint32_t reach = blurs ? params.radius * (uint32_t)quality : 0;
  uint32_t band = reach * 4 > LEAST_BAND ? reach * 4 : LEAST_BAND;

  const _Bool overlaps = source < output + (size_t)output_stride * height &&
                         output < source + (size_t)source_stride * height;
  const _Bool is_in_place = overlaps && source == output && source_stride == output_stride;  // the usual case
  const _Bool has_short_rows = blurs && (!params.radius || params.middle != width - 2 * params.radius);
  const _Bool at_once = has_short_rows || band >= width || (overlaps && !is_in_place);
  if (at_once) {
    band = width;
  }
  const _Bool needs_copy = is_in_place && !at_once;

  const uint32_t widest = smaller(band + 2 * reach, width) + 16;
  const size_t picture_size = (size_t)widest * 4 * height;
  uint8_t *turned = malloc(needs_copy ? 2 * picture_size : picture_size);
  if (!turned) {
    return;
  }
  const int turned_stride = (int)(4 * height);
  BandCopy copy = {.pixels = turned + picture_size, .stride = (int)(4 * widest)};
  for (uint32_t x = 0; x < width; x += band) {
    const uint32_t end = x + smaller(band, width - x);
    const uint32_t right = end + smaller(reach, width - end);
    uint32_t left = !at_once && x > reach ? (x - reach) & ~3u : 0;
    if (!at_once && blurs && right - left < 2 * params.radius + 8) {
      left = right - 2 * params.radius - 8;  // the window has to fit (or the band were the whole width)
    }
    const uint8_t *from = source + 4 * (size_t)left;
    int from_stride = source_stride;
    if (needs_copy) {
      copy_band(&copy, source, source_stride, height, left, right);
      from = copy.pixels;
      from_stride = copy.stride;
    }
    BlurParams cropped;
    if (blurs) {
      cropped = params;
      cropped.middle -= width - (right - left);
    }
    reflashed_box_blur(from, from_stride, turned, turned_stride, right - left, height,
                       blurs ? &cropped : NULL, quality);
    BoxBlurPass(turned + (size_t)(x - left) * turned_stride, turned_stride, output + 4 * (size_t)x,
                output_stride, height, end - x, blur, quality);
  }
  free(turned);
}

// Both of its calls: across from the picture into the turned one, and from there down into the result
void reflashed_blur_pass(uint8_t *source, int source_stride, uint8_t *output, int output_stride,
                         uint32_t width, uint32_t height, double blur, int quality) {
  Across *across = &across_of[helper_index()];
  if (across->token && output == across->token) {
    across->source = source;
    across->stride = source_stride;
    across->blur = blur;
    across->quality = quality;
  } else if (across->token && source == across->token) {
    blur_down(output, output_stride, width, height, blur, quality);
  } else {
    BoxBlurPass(source, source_stride, output, output_stride, width, height, blur, quality);
  }
}

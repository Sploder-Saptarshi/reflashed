// The Sorenson H.263 decoder's deblocking filter (H.263 annex J), run after the picture is decoded, on a copy
// unless the picture is disposable. Desktop Flash Player has it; AIR for iOS keeps the switches
// (Video.deblocking, the flag in the picture header, the macroblock quantisers) but not the filter.
#include <stdint.h>

typedef struct {  // DecodeInstance_t
  int32_t width, height, macroblocks, frames;
  void *fifo;
  int32_t padded_width, padded_height;
  void *coefficients;
  const int32_t *quantisers;  // one a macroblock
  void *motion_vectors;
  int32_t current;
  uint8_t *planes[2][3];
  int32_t y_stride, uv_stride;
  int32_t deblocking;  // Video.deblocking: 0 as the stream says, 1 off, 2 on
} Decoder;

typedef struct {  // Picture_t
  uint8_t time;
  int32_t width, height, macroblocks_across, macroblocks_down;
  int32_t type, deblock, quantiser, version;
} Picture;

enum { AS_THE_STREAM_SAYS = 0, ALWAYS = 2 };

enum { DISPOSABLE = 2 };

static const uint8_t strengths[32] = {0, 1, 1, 2, 2, 3, 3, 4,  4,  4,  5,  5,  6,  6,  7,  7,
                                      7, 8, 8, 8, 9, 9, 9, 10, 10, 10, 11, 11, 11, 12, 12, 12};

static inline int absolute(int value) {
  return value < 0 ? -value : value;
}

static inline int at_least_0(int value) {
  return value > 0 ? value : 0;
}

static inline uint8_t clamp(int value) {
  return value < 0 ? 0 : value > 255 ? 255 : value;
}

// `count` pixels along an edge, which is between p[0] and p[across]. a to d: the standard's
static void filter_edge(uint8_t *p, int along, int across, int count, int strength) {
  for (; count--; p += along) {
    int a = p[-across], b = p[0], c = p[across], d = p[2 * across];
    int difference = a - d + 4 * (c - b);
    int size = absolute(difference) >> 3;
    int inner = at_least_0(size - 2 * at_least_0(size - strength));  // what b and c change by
    int outer = absolute(a - d) >> 2;  // a and d
    if (outer > inner >> 1) {
      outer = inner >> 1;
    }
    if (difference < 0) {
      inner = -inner;
    }
    if (a < d) {
      outer = -outer;
    }
    p[-across] = a - outer;
    p[0] = clamp(b + inner);
    p[across] = clamp(c - inner);
    p[2 * across] = d + outer;
  }
}

// In both directions, a macroblock's middle edge has its own strength; the one it shares with the next
// macroblock, in brightness and in colour, has the next one's

static void filter_horizontal_edges(const Decoder *decoder, uint8_t *const planes[3], int across, int down) {
  int y_stride = decoder->y_stride, uv_stride = decoder->uv_stride;
  for (int row = 0; row < down - 1; row++) {  // the x86 player leaves out the last row's middle edge
    const int32_t *quantisers = decoder->quantisers + row * across;
    for (int column = 0; column < across; column++) {
      int strength = strengths[quantisers[column]], next_strength = strengths[quantisers[column + across]];
      uint8_t *middle = planes[0] + (16 * row + 7) * y_stride + 16 * column;
      filter_edge(middle, 1, y_stride, 16, strength);
      filter_edge(middle + 8 * y_stride, 1, y_stride, 16, next_strength);
      int chroma = (8 * row + 7) * uv_stride + 8 * column;
      filter_edge(planes[1] + chroma, 1, uv_stride, 8, next_strength);
      filter_edge(planes[2] + chroma, 1, uv_stride, 8, next_strength);
    }
  }
}

static void filter_vertical_edges(const Decoder *decoder, uint8_t *const planes[3], int across, int down) {
  int y_stride = decoder->y_stride, uv_stride = decoder->uv_stride;
  for (int column = 0; column < across; column++) {
    for (int row = 0; row < down; row++) {
      const int32_t *quantiser = decoder->quantisers + row * across + column;
      uint8_t *middle = planes[0] + 16 * row * y_stride + 16 * column + 7;
      filter_edge(middle, y_stride, 1, 16, strengths[quantiser[0]]);
      if (column == across - 1) {
        continue;
      }
      int next_strength = strengths[quantiser[1]];
      filter_edge(middle + 8, y_stride, 1, 16, next_strength);
      int chroma = 8 * row * uv_stride + 8 * column + 7;
      filter_edge(planes[1] + chroma, uv_stride, 1, 8, next_strength);
      filter_edge(planes[2] + chroma, uv_stride, 1, 8, next_strength);
    }
  }
}

// Returns the index of the picture to show
int reflashed_h263_post(Decoder *decoder, const Picture *picture) {
  int current = decoder->current;
  _Bool is_on = decoder->deblocking == ALWAYS ||
                (decoder->deblocking == AS_THE_STREAM_SAYS && picture->deblock);
  if (!is_on) {
    return current;
  }
  int shown = picture->type == DISPOSABLE ? current : current ^ 1;
  uint8_t **planes = decoder->planes[shown];
  if (shown != current) {
    uint8_t **decoded = decoder->planes[current];
    int uv_size = decoder->uv_stride * (decoder->height / 2);
    __builtin_memcpy(planes[0], decoded[0], decoder->y_stride * decoder->height);
    __builtin_memcpy(planes[1], decoded[1], uv_size);
    __builtin_memcpy(planes[2], decoded[2], uv_size);
  }
  int across = decoder->width / 16, down = decoder->height / 16;
  filter_horizontal_edges(decoder, planes, across, down);
  filter_vertical_edges(decoder, planes, across, down);
  return shown;
}

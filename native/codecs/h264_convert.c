// The pictures Flash Player's decoder hands on are 8 bit 4:2:0, so:
//  - of 4:2:2 only the even rows of the chroma count, and 4:4:4 shows nothing at all, nor does anything of
//  its profile
//    (244), nor more than ten bits (ffmpeg.patch);
//  - ten bits lose two: a - 2 >> 2, and the last pixel of a row (after the SIMD loop) a + 2 >> 2 (of the
//  picture as
//    coded, so mostly in what is cropped);
//  - streams that may have fields (ffmpeg.patch flags them) are deinterlaced: each row of the luma is the
//  mean of itself
//    and the next (also below the crop), the chroma stays.
#include "h264.h"
#include <string.h>
#include "libavutil/mem.h"
#include "libavutil/pixdesc.h"

_Bool h264_need_buffer(H264 *t, int size) {
  if (t->bufferSize < size) {
    av_free(t->buffer);
    t->buffer = av_malloc(size);
    t->bufferSize = t->buffer ? size : 0;
  }
  return t->buffer != 0;
}

static uint8_t to_byte(int value) {
  return value > 255 ? 255 : value;
}

// extra: how many bits are too many. atEnd: the row's last pixel is the last that is coded
static void reduce_depth(uint8_t *to, const uint16_t *from, int width, int extra, _Bool atEnd) {
  int half = 1 << (extra - 1);
  for (int x = 0; x < width; x++) {
    to[x] = to_byte(from[x] < half ? 0 : (from[x] - half) >> extra);
  }
  if (atEnd) {
    to[width - 1] = to_byte((from[width - 1] + half) >> extra);
  }
}

static void blend_rows(uint8_t *rows, int stride, int width, int height) {
  for (int y = 0; y < height - 1; y++) {
    uint8_t *row = rows + y * stride, *next = row + stride;
    for (int x = 0; x < width; x++) {
      row[x] = (row[x] + next[x]) >> 1;
    }
  }
}

// Changes the picture's planes and strides to those of what the player gets; false: it shows nothing
_Bool h264_to_420(H264 *t, AVFrame *f) {
  const AVPixFmtDescriptor *format = av_pix_fmt_desc_get(f->format);
  if (!format || t->decoder->profile == 244 || (format->nb_components > 1 && format->log2_chroma_w != 1)) {
    return 0;
  }
  _Bool gray = format->nb_components == 1, interlaced = !!(f->flags & AV_FRAME_FLAG_INTERLACED);
  int extraBits = format->comp[0].depth - 8;
  if (!gray && format->log2_chroma_h == 0) {
    f->linesize[1] *= 2;
    f->linesize[2] *= 2;
  }
  if (!gray && !extraBits && !interlaced) {
    return 1;
  }

  int width = f->width, height = f->height;
  int chromaWidth = (width + 1) >> 1, chromaHeight = (height + 1) >> 1;
  int lumaStride = (width + 31) & ~15, chromaStride = (chromaWidth + 31) & ~15;
  if (!h264_need_buffer(t, lumaStride * (height + 1) + 2 * chromaStride * chromaHeight)) {
    return 0;
  }
  _Bool atEnd = f->crop_left + width == t->decoder->coded_width;
  _Bool hasRowBelow = t->decoder->coded_height - (int)f->crop_top > height;

  uint8_t *out = t->buffer;
  for (int plane = 0; plane < 3; plane++) {
    _Bool chroma = plane > 0;
    int planeWidth = chroma ? chromaWidth : width, stride = chroma ? chromaStride : lumaStride;
    int rows = chroma ? chromaHeight : height + (interlaced && hasRowBelow);
    for (int y = 0; y < rows; y++) {
      uint8_t *to = out + y * stride;
      const uint8_t *from = f->data[plane] + y * f->linesize[plane];
      if (chroma && gray) {
        memset(to, 128, planeWidth);
      } else if (extraBits > 0) {
        reduce_depth(to, (const uint16_t *)from, planeWidth, extraBits, atEnd);
      } else {
        memcpy(to, from, planeWidth);
      }
    }
    if (!chroma && interlaced) {
      blend_rows(out, stride, planeWidth, rows);
    }
    f->data[plane] = out;
    f->linesize[plane] = stride;
    out += stride * rows;
  }
  return 1;
}

// NV12's chroma, U and V in turns, to a plane of each
void h264_split_chroma(const uint8_t *from, int stride, uint8_t *u, uint8_t *v, int width, int height) {
  for (int y = 0; y < height; y++) {
    uint8_t *restrict uRow = u + y * width, *restrict vRow = v + y * width;
    const uint8_t *restrict row = from + y * stride;
    for (int x = 0; x < width; x++) {
      uRow[x] = row[2 * x];
      vRow[x] = row[2 * x + 1];
    }
  }
}

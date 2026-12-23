// The H.264 decoder's state, which its parts share
#pragma once
#include <stdint.h>
#include "libavcodec/avcodec.h"

// Payload {vtable: [3] Release; type 4: 9 video, 12 codec change; timestamp 8; size 12; data 20 (an FLV video
// tag)}
typedef struct {
  void (**vtable)(void *);
  int type, ts, size, f16;
  uint8_t *data;
} Payload;

// VideoFrame, 60 bytes: IVideoDecoder's picture, {timestamp 0, YUVPlane* 4, ..., colour space 20, ..., width
// 40, height 44}
typedef struct {
  int ts;
  void *yuv, *canvas, *buffer, *plane;
  int colorspace;
  int16_t f24;
  uint8_t full;
  int f28, f32, f36, width, height, f48, f52, f56;
} VideoFrame;

_Static_assert(sizeof(VideoFrame) == 60, "VideoFrame");

typedef struct {  // FlashVideo::SyncVideoAdapterBase, 124 bytes, then ours
  void **vtable, *player;
  // VideoMetaData
  int codec, audio, width, height, f24;
  void **notifier;
  void *factory;
  int type, f40, ppflags, f48;
  int firstTime, refs;  // firstTime: earlier pictures are decoded but not shown
  VideoFrame frame;
  int hasFrame;
  AVCodecContext *decoder;
  AVPacket *packet;
  AVFrame *picture;
  uint8_t *config;  // the avcC of the latest sequence
  int configSize;
  _Bool configIsNew, draining, ended;
  uint8_t *buffer;  // for a picture that has to be converted
  int bufferSize;
  // the browser's decoder
  int browser;  // its number, or 0
  int reorderDepth, lastShown, matrix, fullRange;
  _Bool held;  // a payload waits for room
  _Bool endWanted;  // the data has ended, and the decoder is yet to be told
  _Bool skipShown;  // FFmpeg comes to pictures that the browser has shown already
  struct KeptPacket *kept, **keptEnd;
  uint8_t *keptConfig;  // the one before the first of the kept packets
  int keptConfigSize;
} H264;

_Static_assert(__builtin_offsetof(H264, decoder) == 124, "SyncVideoAdapterBase");

// h264_kept.c: the packets since the last key frame, for FFmpeg if the browser gives up
typedef struct KeptPacket {
  struct KeptPacket *next;
  int size, pts, dts;
  _Bool isConfig, isKey;
  uint8_t data[];
} KeptPacket;

void h264_keep(H264 *t, KeptPacket about, const uint8_t *data);
void h264_drop_first(H264 *t);
void h264_drop_all(H264 *t);
void h264_drop_shown(H264 *t, int pts);
void h264_set_kept_config(H264 *t, const uint8_t *config, int size);

// h264_convert.c
_Bool h264_need_buffer(H264 *t, int size);
_Bool h264_to_420(H264 *t, AVFrame *picture);
void h264_split_chroma(const uint8_t *from, int stride, uint8_t *u, uint8_t *v, int width, int height);

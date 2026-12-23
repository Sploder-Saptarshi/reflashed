// H.264 for AIR's video pipeline. AIR's iOS runtime has everything of Flash's NetStream but this decoder and
// AAC's (aac.c), which it left to the phone's hardware. This one is a SyncVideoAdapterBase, next to AIR's own
// for Sorenson and VP6. AIR's factories are air_orig_* (native/retarget/ir-patches.txt).
//
// Two decoders do the work:
//  - The browser's (WebCodecs, src/player/host/media/video-decoder.ts): the GPU's, as Flash Player's "Enable
//  hardware
//    acceleration" uses it, and beside the page instead of on it. It gets 8 bit 4:2:0 progressive streams
//    while NetStream.useHardwareDecoder is true (the default).
//  - FFmpeg (native/build/ffmpeg.sh) for all others, and when the browser gives up, in the middle of a stream
//  too: that is
//    what h264_kept.c keeps packets for.
#include "h264.h"
#include <string.h>
#include "libavutil/mem.h"
#include "../air-names.h"

void *SystemNew(unsigned long size, int options);  // options 1: zeroed
void SystemDelete(void *p);

extern void *SorensonSWAdapter_vtable[];
void *SyncVideoAdapterBase_constructBase(void *t, void *player);
void *SyncVideoAdapterBase_destroyBase(void *t);
void SyncVideoAdapterBase_Seek(void *t, int ms);
void SyncVideoAdapterBase_NotifyEOF(void *t);
_Bool CreateAndFillVideoFrame(VideoFrame *f, void *decoder, void *factory, int width, int height, _Bool copy);
void *FlashString_assign(void *string, const char *text);

// platform/threads/background_threads.c
void reflashed_coro_soon(void);  // the running thread's next sleep ends at once
void *reflashed_coro_self(void);

typedef struct {
  int time, width, height, isNv12;
  int lumaStride, chromaStride, u, v;  // u, v: offsets
  int size;
} BrowserPicture;

enum { TAKE_FAILED = -1, TAKE_NOTHING, TAKE_PICTURE, TAKE_ENDED };

#define IMPORT(name) __attribute__((import_module("env"), import_name(name)))
IMPORT("host_vdec_open") int host_vdec_open(void);
IMPORT("host_vdec_config") void host_vdec_config(int id, const uint8_t *config, int size);
IMPORT("host_vdec_send") void host_vdec_send(int id, const uint8_t *data, int size, int pts, int isKey);
IMPORT("host_vdec_room") int host_vdec_room(int id, int reorderDepth);  // whether it should get more now
IMPORT("host_vdec_take") int host_vdec_take(int id, BrowserPicture *picture, void *thread);
IMPORT("host_vdec_copy") void host_vdec_copy(int id, uint8_t *to);
IMPORT("host_vdec_end") void host_vdec_end(int id);
IMPORT("host_vdec_seek") void host_vdec_seek(int id, int firstTime);
IMPORT("host_vdec_close") void host_vdec_close(int id);

/* --- the stream's configuration --- */

static void set_config(H264 *t, const uint8_t *config, int size) {
  av_free(t->config);
  t->config = av_malloc(size);
  memcpy(t->config, config, t->configSize = size);
}

static AVCodecContext *open_ffmpeg(const uint8_t *config, int size) {
  AVCodecContext *decoder = avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_H264));
  decoder->extradata = av_mallocz(size + AV_INPUT_BUFFER_PADDING_SIZE);
  memcpy(decoder->extradata, config, decoder->extradata_size = size);
  // Pictures leave in display order from the first one on; Baseline has no reordering, so nothing is held
  // back there
  if (size > 1 && config[1] != 66) {
    decoder->strict_std_compliance = FF_COMPLIANCE_STRICT;
  }
  decoder->thread_count = 1;
  if (avcodec_open2(decoder, decoder->codec, 0) < 0) {
    avcodec_free_context(&decoder);
  }
  return decoder;
}

static _Bool wants_hardware(const H264 *t) {
  const char *netStream = t->factory ? *(char **)((char *)t->factory + 8) : 0;
  return netStream && netStream[52780];
}

// Whether the stream is one for the browser
static _Bool suits_browser(H264 *t) {
  int ff_h264_stream_info(AVCodecContext * c, int *info);  // ffmpeg.patch
  int info[4];
  if (!t->decoder || t->configSize < 7 || !wants_hardware(t) || !ff_h264_stream_info(t->decoder, info) ||
      !info[0]) {
    return 0;
  }
  t->reorderDepth = info[1];
  t->matrix = info[2];
  t->fullRange = info[3];
  return 1;
}

// The browser gave up: FFmpeg goes through what was kept (get_frame)
static void switch_to_ffmpeg(H264 *t) {
  host_vdec_close(t->browser);
  t->browser = 0;
  t->skipShown = 1;
  avcodec_free_context(&t->decoder);
  t->decoder = open_ffmpeg(t->keptConfig, t->keptConfigSize);
  if (!t->decoder) {
    h264_drop_all(t);
  }
}

static void change_config(H264 *t, const uint8_t *config, int size) {
  if (t->configSize == size && !memcmp(t->config, config, size)) {
    return;
  }
  set_config(t, config, size);
  if (t->browser) {
    avcodec_free_context(&t->decoder);
    t->decoder = open_ffmpeg(config, size);
    h264_keep(t, (KeptPacket){.size = size, .isConfig = 1}, config);
    if (suits_browser(t)) {
      host_vdec_config(t->browser, config, size);
    } else {
      switch_to_ffmpeg(t);
    }
  } else if (t->decoder) {
    t->configIsNew = 1;
  } else {
    t->decoder = open_ffmpeg(config, size);
    if (suits_browser(t) && (t->browser = host_vdec_open())) {
      h264_set_kept_config(t, config, size);
      host_vdec_config(t->browser, config, size);
    }
  }
}

/* --- packets --- */

static void send_to_ffmpeg(H264 *t, const uint8_t *data, int size, int pts, int dts, _Bool isKey) {
  if (av_new_packet(t->packet, size)) {
    return;
  }
  memcpy(t->packet->data, data, size);
  t->packet->pts = pts;
  t->packet->dts = dts;
  if (isKey) {
    t->packet->flags |= AV_PKT_FLAG_KEY;
  }
  if (t->configIsNew) {
    uint8_t *config = av_packet_new_side_data(t->packet, AV_PKT_DATA_NEW_EXTRADATA, t->configSize);
    if (config) {
      memcpy(config, t->config, t->configSize);
    }
    t->configIsNew = 0;
  }
  // The decode thread has just taken every finished picture, so it has room
  avcodec_send_packet(t->decoder, t->packet);
  av_packet_unref(t->packet);
}

// Gives FFmpeg the next of the kept packets
static _Bool replay_kept(H264 *t) {
  KeptPacket *packet = t->kept;
  if (!packet) {
    return 0;
  }
  if (packet->isConfig) {
    set_config(t, packet->data, packet->size);
    t->configIsNew = 1;
  } else {
    send_to_ffmpeg(t, packet->data, packet->size, packet->pts, packet->dts, packet->isKey);
  }
  h264_drop_first(t);
  return 1;
}

static void decode(H264 *t, const uint8_t *data, int size, int pts, int dts, _Bool isKey) {
  if (t->browser) {
    t->draining = t->ended = 0;
    h264_keep(t, (KeptPacket){.size = size, .pts = pts, .dts = dts, .isKey = isKey}, data);
    host_vdec_send(t->browser, data, size, pts, isKey);
    return;
  }
  if (t->draining) {
    avcodec_flush_buffers(t->decoder);
    t->draining = t->ended = 0;
  }
  send_to_ffmpeg(t, data, size, pts, dts, isKey);
}

// 24 bits with a sign, as FP35's H264Utils::GetPTS limits them
static int composition_time(const uint8_t *p) {
  int time = (int)((unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8) >> 8;
  return time < -8000 ? -8000 : time > 8000 ? 8000 : time;
}

// ConsumeData: a payload is an FLV video tag, [frame type | 7] [what it is] [composition time] and the data.
// False: not now, the thread offers it again
static _Bool consume(H264 *t, Payload *payload, _Bool unused) {
  enum { CODEC_CHANGE = 12, HEADER = 5 };

  enum { CONFIG, NAL_UNITS };

  _Bool hasRoom = t->browser ? host_vdec_room(t->browser, t->reorderDepth) : !t->kept;
  t->held = !t->endWanted && !hasRoom;
  if (t->held) {
    return 0;
  }
  const uint8_t *tag = payload->data;
  int size = payload->size - HEADER;
  if (payload->type != CODEC_CHANGE && tag && size > 0) {
    if (tag[1] == CONFIG) {
      change_config(t, tag + HEADER, size);
    } else if (tag[1] == NAL_UNITS && t->decoder) {
      decode(t, tag + HEADER, size, payload->ts + composition_time(tag + 2), payload->ts, tag[0] >> 4 == 1);
    }
  }
  payload->vtable[3](payload);
  return 1;
}

/* --- pictures --- */

// The number of the player's matrix: the desktop's choice, 709 for what it does not know
static int player_matrix(int matrix) {
  switch (matrix) {
  case AVCOL_SPC_BT470BG:
  case AVCOL_SPC_SMPTE170M: return 0;
  case AVCOL_SPC_SMPTE240M: return 2;
  case AVCOL_SPC_FCC: return 3;
  default: return 1;
  }
}

typedef struct {
  int width, height;
  uint8_t *planes[3];
  int lumaStride, chromaStride;
  int matrix;
  _Bool fullRange;
  int time;
} Picture;

static _Bool give_picture(H264 *t, VideoFrame *out, Picture picture) {
  // what CreateAndFillVideoFrame reads of a software decoder: its size and its planes
  struct {
    int f0[5], width, height, f28[5];
    uint8_t **planes;
    int lumaStride, chromaStride, alphaStride;
    uint8_t f64;
    int f68[2];
  } decoder = {
      .width = picture.width,
      .height = picture.height,
      .planes = picture.planes,
      .lumaStride = picture.lumaStride,
      .chromaStride = picture.chromaStride,
  };

  memset(out, 0, sizeof *out);
  out->colorspace = player_matrix(picture.matrix);
  out->full = picture.fullRange;
  _Bool ok = CreateAndFillVideoFrame(out, &decoder, t->factory, picture.width, picture.height, 1);
  out->width = t->width = picture.width;
  out->height = t->height = picture.height;
  out->ts = picture.time;
  return ok;
}

static void announce_end(H264 *t) {
  if (!t->ended) {
    t->ended = 1;
    SyncVideoAdapterBase_NotifyEOF(t);
  }
}

// Whether the decoder is to be told now that the data has ended
static _Bool begin_draining(H264 *t) {
  if (!t->endWanted || t->held) {
    return 0;
  }
  t->endWanted = 0;
  t->draining = 1;
  return 1;
}

// Room for the picture, and for its chroma once more to split it
static _Bool has_room_for(H264 *t, const BrowserPicture *picture) {
  int chromaSize = ((picture->width + 1) >> 1) * ((picture->height + 1) >> 1);
  return h264_need_buffer(t, picture->size + (picture->isNv12 ? 2 * chromaSize : 0));
}

static _Bool give_browser_picture(H264 *t, VideoFrame *out, const BrowserPicture *from) {
  int chromaWidth = (from->width + 1) >> 1, chromaHeight = (from->height + 1) >> 1;
  int chromaSize = chromaWidth * chromaHeight;
  uint8_t *planes = t->buffer;
  host_vdec_copy(t->browser, planes);
  h264_drop_shown(t, from->time);
  if (from->time < t->firstTime) {
    return 0;
  }
  Picture picture = {
      .width = from->width,
      .height = from->height,
      .planes = {planes, planes + from->u, planes + from->v},
      .lumaStride = from->lumaStride,
      .chromaStride = from->chromaStride,
      .matrix = t->matrix,
      .fullRange = t->fullRange,
      .time = from->time,
  };
  if (from->isNv12) {
    picture.planes[1] = planes + from->size;
    picture.planes[2] = picture.planes[1] + chromaSize;
    picture.chromaStride = chromaWidth;
    h264_split_chroma(planes + from->u, from->chromaStride, picture.planes[1], picture.planes[2], chromaWidth,
                      chromaHeight);
  }
  return give_picture(t, out, picture);
}

static _Bool get_browser_frame(H264 *t, VideoFrame *out) {
  if (begin_draining(t)) {
    host_vdec_end(t->browser);
  }
  BrowserPicture picture;
  int result;
  while ((result = host_vdec_take(t->browser, &picture, reflashed_coro_self())) == TAKE_PICTURE) {
    if (!has_room_for(t, &picture)) {
      return 0;
    }
    if (give_browser_picture(t, out, &picture)) {
      return 1;
    }
  }
  if (result == TAKE_ENDED) {
    announce_end(t);
  }
  if (result == TAKE_FAILED) {
    if (t->draining && !t->ended) {
      t->endWanted = 1;
    }
    t->draining = 0;
    switch_to_ffmpeg(t);
  }
  return 0;
}

// Whether FFmpeg's picture is to be shown: it may be before the seek point, or one that the browser has shown
static _Bool is_due(H264 *t, const AVFrame *frame) {
  if (t->skipShown && frame->pts <= t->lastShown) {
    return 0;
  }
  t->skipShown = 0;
  return frame->pts >= t->firstTime;
}

static _Bool get_ffmpeg_frame(H264 *t, VideoFrame *out) {
  AVFrame *frame = t->picture;
  while (t->decoder) {
    int result = avcodec_receive_frame(t->decoder, frame);
    if (result == AVERROR_EOF && t->draining) {
      announce_end(t);
    }
    if (result == AVERROR(EAGAIN)) {
      if (replay_kept(t)) {
        continue;
      }
      if (begin_draining(t)) {
        avcodec_send_packet(t->decoder, 0);
        continue;
      }
    }
    if (result < 0) {
      return 0;
    }
    _Bool given = is_due(t, frame) && h264_to_420(t, frame) &&
                  give_picture(t, out,
                               (Picture){
                                   .width = frame->width,
                                   .height = frame->height,
                                   .planes = {frame->data[0], frame->data[1], frame->data[2]},
                                   .lumaStride = frame->linesize[0],
                                   .chromaStride = frame->linesize[1],
                                   .matrix = frame->colorspace,
                                   .fullRange = frame->color_range == AVCOL_RANGE_JPEG,
                                   .time = (int)frame->pts,
                               });
    av_frame_unref(frame);
    if (given) {
      return 1;
    }
  }
  return 0;
}

static _Bool get_frame(H264 *t, int time, VideoFrame *out, _Bool unused) {
  if (t->browser && get_browser_frame(t, out)) {
    return 1;
  }
  // which it may just have given up
  return !t->browser && get_ffmpeg_frame(t, out);
}

/* --- the rest of a SyncVideoAdapterBase --- */

// The end of the data: the pictures still held for reordering come out next, then the end is announced
static void data_ended(H264 *t) {
  if (!t->decoder) {
    SyncVideoAdapterBase_NotifyEOF(t);
    return;
  }
  if (!t->draining) {
    t->endWanted = 1;
  }
  reflashed_coro_soon();
}

static void seek(H264 *t, int ms) {
  SyncVideoAdapterBase_Seek(t, ms);
  if (t->browser) {
    h264_drop_all(t);
    if (t->config) {
      h264_set_kept_config(t, t->config, t->configSize);
    }
    host_vdec_seek(t->browser, t->firstTime);
  } else if (t->decoder) {
    if (t->kept) {
      h264_drop_all(t);
      set_config(t, t->keptConfig, t->keptConfigSize);
      t->configIsNew = 1;
    }
    avcodec_flush_buffers(t->decoder);
  }
  t->draining = t->ended = t->endWanted = t->held = t->skipShown = 0;
  t->lastShown = INT32_MIN;
}

static _Bool get_name(H264 *t, void *string) {
  FlashString_assign(string, "H.264");
  return 1;
}

static _Bool decompress(H264 *t, Payload *payload, VideoFrame *out) {
  return 0;
}

static _Bool initialize(H264 *t) {
  return 1;
}

static void *destroy(H264 *t) {
  if (t->browser) {
    host_vdec_close(t->browser);
  }
  h264_drop_all(t);
  av_freep(&t->keptConfig);
  avcodec_free_context(&t->decoder);
  av_packet_free(&t->packet);
  av_frame_free(&t->picture);
  av_freep(&t->config);
  av_freep(&t->buffer);
  return SyncVideoAdapterBase_destroyBase(t);
}

static void destroy_and_free(H264 *t) {
  destroy(t);
  SystemDelete(t);
}

static void *new_decoder(void) {
  static void *vtable[27];
  if (!vtable[0]) {
    memcpy(vtable, SorensonSWAdapter_vtable + 2, sizeof vtable);
    vtable[0] = destroy;
    vtable[1] = destroy_and_free;
    vtable[6] = consume;
    vtable[8] = data_ended;
    vtable[12] = seek;
    vtable[15] = get_frame;
    vtable[23] = get_name;
    vtable[24] = decompress;
    vtable[25] = initialize;
    vtable[26] = 0;
    av_log_set_level(AV_LOG_QUIET);
  }
  H264 *t = SystemNew(sizeof *t, 1);
  SyncVideoAdapterBase_constructBase(t, 0);
  t->vtable = vtable;
  t->packet = av_packet_alloc();
  t->picture = av_frame_alloc();
  t->lastShown = INT32_MIN;
  return t;
}

/* --- what AIR asks --- */

enum { CODEC_H264 = 7, NO_AUDIO = 2048 };

void *air_orig_CreateAsyncDecoder(void *factory, int codec, int audio);

void *VideoClassFactoryImpl_CreateAsyncDecoder(void *factory, int codec, int audio) {
  void *decoder = air_orig_CreateAsyncDecoder(factory, codec, audio);
  return decoder || codec != CODEC_H264 || audio != NO_AUDIO ? decoder : new_decoder();
}

typedef struct {
  int *videoCodecs, room, count;
} Capabilities;  // the audio codecs follow

_Bool air_orig_AVGetCapabilities(void *t, void *factory, void *capabilities);

// H.264 as well
_Bool AsyncAVDecoder_GetCapabilities(void *t, void *factory, void *capabilities) {
  _Bool result = air_orig_AVGetCapabilities(t, factory, capabilities);
  Capabilities *all = capabilities;
  if (all->room > all->count) {
    all->videoCodecs[all->count] = CODEC_H264;
  }
  all->count++;
  return result;
}

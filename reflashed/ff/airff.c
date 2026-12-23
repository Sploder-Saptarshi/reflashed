// H.264 and AAC for AIR's video pipeline, decoded by FFmpeg (reflashed/player/build_ff.sh).
// AIR's iOS runtime has everything of Flash's NetStream but these two decoders, which it left to the phone's
// hardware. Both classes here are the shape of AIR's own software codecs: the H.264 decoder is a
// SyncVideoAdapterBase next to Sorenson's and VP6's, the AAC one a CSoundDecomp next to MP3's. AIR's
// factories are air_orig_* (tools/air/irpatch.txt).
#include <stdint.h>
#include <string.h>
#include "libavcodec/avcodec.h"
#include "libavutil/channel_layout.h"
#include "libavutil/mem.h"
#include "libavutil/pixdesc.h"

void *_ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(unsigned long n, int opts);  // opts 1: zeroed
void _ZN4MMgc12SystemDeleteEPv(void *p);
#define SysNew(n) _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(n, 1)
#define SysDelete _ZN4MMgc12SystemDeleteEPv

// ---------------------------------------------------------------- H.264
// Payload {vtable: [3] Release; type 4: 9 video, 12 codec change; timestamp 8; size 12; data 20 (an FLV video
// tag)}
typedef struct {
  void (**vt)(void *);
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
  void **vt, *player;
  // VideoMetaData
  int codec, audio, width, height, f24;
  void **notifier;
  void *factory;
  int type, f40, ppflags, f48;
  int minTs, refs;
  VideoFrame frame;
  int hasFrame;
  AVCodecContext *cc;
  AVPacket *pkt;
  AVFrame *pic;
  uint8_t *extra;
  int nextra;
  _Bool newExtra, draining, eof;
  uint8_t *flat;
  int room;
  // the browser's decoder
  int hw, dpb, lastOut, matrix, full;
  _Bool held, eofWanted, skip;
  struct Chunk *list, **end;
  uint8_t *base;
  int nbase;
} H264;

_Static_assert(__builtin_offsetof(H264, cc) == 124, "SyncVideoAdapterBase");

extern void *_ZTVN10FlashVideo17SorensonSWAdapterE[];
void *_ZN10FlashVideo20SyncVideoAdapterBaseC2EP8CTPlayer(void *t, void *player);
void *_ZN10FlashVideo20SyncVideoAdapterBaseD2Ev(void *t);
void _ZN10FlashVideo20SyncVideoAdapterBase4SeekEi(void *t, int ms);
void _ZN10FlashVideo20SyncVideoAdapterBase9NotifyEOFEv(void *t);
_Bool _ZN10FlashVideo23CreateAndFillVideoFrameERNS_10VideoFrameEP20DecompressorInstancePNS_17VideoClassFactoryEiib(
    VideoFrame *f, void *inst, void *factory, int w, int h, _Bool copy);
void *_ZN11FlashStringaSEPKc(void *s, const char *c);
void air_coro_soon(void);  // plat/threads.c: the running thread's next sleep ends at once

// The browser's own decoder (WebCodecs, src/player/host/video-decoder.ts host_vdec_*): the GPU's, as Flash
// Player's "Enable hardware acceleration" uses it, and beside the page instead of on it. It gets 8 bit 4:2:0
// progressive streams while NetStream.useHardwareDecoder is true (the default). Everything since the last key
// frame whose pictures aren't all out yet is kept, so FFmpeg can take over in the middle when the browser
// gives up.
#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
IMPORT("host_vdec_open") int host_vdec_open(void);
IMPORT("host_vdec_config") void host_vdec_config(int id, const uint8_t *extra, int n);
IMPORT("host_vdec_send") void host_vdec_send(int id, const uint8_t *d, int n, int pts, int key);
// whether it should get more now
IMPORT("host_vdec_room") int host_vdec_room(int id, int dpb);
// -1 failed, 0 nothing yet, 1 a picture, 2 all are out (after host_vdec_end)
IMPORT("host_vdec_take") int host_vdec_take(int id, int *info, void *coro);
IMPORT("host_vdec_copy") void host_vdec_copy(int id, uint8_t *to);
IMPORT("host_vdec_end") void host_vdec_end(int id);
IMPORT("host_vdec_seek") void host_vdec_seek(int id, int minTs);
IMPORT("host_vdec_close") void host_vdec_close(int id);
void *air_coro_self(void);
int ff_h264_stream_info(AVCodecContext *c, int *o);  // ffmpeg.patch

typedef struct Chunk {
  struct Chunk *next;
  int n, pts, dts;
  _Bool config, key;
  uint8_t d[];
} Chunk;

static void keep(H264 *t, const uint8_t *d, int n, int pts, int dts, _Bool config, _Bool key) {
  Chunk *c = av_malloc(sizeof *c + n);
  if (!c) {
    return;
  }
  *c = (Chunk){.n = n, .pts = pts, .dts = dts, .config = config, .key = key};
  memcpy(c->d, d, n);
  if (!t->list) {
    t->end = &t->list;
  }
  *t->end = c;
  t->end = &c->next;
}

static void set_base(H264 *t, const uint8_t *d, int n) {
  av_freep(&t->base);
  t->base = av_malloc(n);
  memcpy(t->base, d, t->nbase = n);
}

static void drop(H264 *t) {
  Chunk *c = t->list;
  if (c->config) {
    set_base(t, c->d, c->n);
  }
  t->list = c->next;
  av_free(c);
}

static void drop_all(H264 *t) {
  while (t->list) {
    drop(t);
  }
}

// pictures up to pts are out: what lies before the last such key frame isn't needed
static void shown(H264 *t, int pts) {
  Chunk *k = 0;
  t->lastOut = pts;
  for (Chunk *c = t->list; c; c = c->next) {
    if (c->key && c->pts <= pts) {
      k = c;
    }
  }
  while (k && t->list != k) {
    drop(t);
  }
}

static void *h264_d1(H264 *t) {
  if (t->hw) {
    host_vdec_close(t->hw);
  }
  drop_all(t);
  av_freep(&t->base);
  avcodec_free_context(&t->cc);
  av_packet_free(&t->pkt);
  av_frame_free(&t->pic);
  av_freep(&t->extra);
  av_freep(&t->flat);
  return _ZN10FlashVideo20SyncVideoAdapterBaseD2Ev(t);
}

static void h264_d0(H264 *t) {
  h264_d1(t);
  SysDelete(t);
}

static void h264_open(H264 *t) {
  t->cc = avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_H264));
  t->cc->extradata = av_mallocz(t->nextra + AV_INPUT_BUFFER_PADDING_SIZE);
  memcpy(t->cc->extradata, t->extra, t->cc->extradata_size = t->nextra);
  // pictures leave in display order from the first one on; Baseline has no reordering, so nothing is held
  // back there
  if (t->nextra > 1 && t->extra[1] != 66) {
    t->cc->strict_std_compliance = FF_COMPLIANCE_STRICT;
  }
  t->cc->thread_count = 1;
  if (avcodec_open2(t->cc, t->cc->codec, 0) < 0) {
    avcodec_free_context(&t->cc);
  }
}

// whether the stream in `extra` is one for the browser
static _Bool h264_hwable(H264 *t) {
  int o[4];
  char *ns = t->factory ? *(char **)((char *)t->factory + 8) : 0;
  if (!t->cc || t->nextra < 7 || !ns || !ns[52780] || !ff_h264_stream_info(t->cc, o) || !o[0]) {
    return 0;
  }
  t->dpb = o[1];
  t->matrix = o[2];
  t->full = o[3];
  return 1;
}

// the browser gave up: FFmpeg goes through what was kept (h264_getframe)
static void h264_software(H264 *t) {
  host_vdec_close(t->hw);
  t->hw = 0;
  t->skip = 1;
  uint8_t *e = t->extra;
  int n = t->nextra;
  avcodec_free_context(&t->cc);
  t->extra = t->base;
  t->nextra = t->nbase;
  h264_open(t);
  t->extra = e;
  t->nextra = n;
  if (!t->cc) {
    drop_all(t);
  }
}

static void h264_send(H264 *t, const uint8_t *d, int n, int pts, int dts, _Bool key) {
  if (av_new_packet(t->pkt, n)) {
    return;
  }
  memcpy(t->pkt->data, d, n);
  t->pkt->pts = pts;
  t->pkt->dts = dts;
  if (key) {
    t->pkt->flags |= AV_PKT_FLAG_KEY;
  }
  if (t->newExtra) {
    uint8_t *s = av_packet_new_side_data(t->pkt, AV_PKT_DATA_NEW_EXTRADATA, t->nextra);
    if (s) {
      memcpy(s, t->extra, t->nextra);
    }
    t->newExtra = 0;
  }
  // the decode thread has just taken every finished picture, so it has room
  avcodec_send_packet(t->cc, t->pkt);
  av_packet_unref(t->pkt);
}

static _Bool h264_replay(H264 *t) {  // the next of the kept packets
  Chunk *c = t->list;
  if (!c) {
    return 0;
  }
  if (c->config) {
    av_free(t->extra);
    t->extra = av_malloc(c->n);
    memcpy(t->extra, c->d, t->nextra = c->n);
    t->newExtra = 1;
  } else {
    h264_send(t, c->d, c->n, c->pts, c->dts, c->key);
  }
  drop(t);
  return 1;
}

// ConsumeData: a payload is an FLV video tag, [frame type | 7] [0 avcC, 1 NAL units, 2 end of sequence]
// [composition time] false: not now, the thread offers it again
static _Bool h264_consume(H264 *t, Payload *p, _Bool b) {
  uint8_t *d = p->data;
  int n = p->size;
  if ((t->held = !t->eofWanted && (t->hw ? !host_vdec_room(t->hw, t->dpb) : !!t->list))) {
    return 0;
  }
  if (p->type != 12 && d && n >= 5) {
    if (d[1] == 0 && n > 5 && !(t->nextra == n - 5 && !memcmp(t->extra, d + 5, n - 5))) {
      av_freep(&t->extra);
      t->extra = av_malloc(n - 5);
      memcpy(t->extra, d + 5, t->nextra = n - 5);
      if (t->hw) {
        AVCodecContext *was = t->cc;
        t->cc = 0;
        h264_open(t);
        avcodec_free_context(&was);
        keep(t, t->extra, t->nextra, 0, 0, 1, 0);
        if (h264_hwable(t)) {
          host_vdec_config(t->hw, t->extra, t->nextra);
        } else {
          h264_software(t);
        }
      } else if (t->cc) {
        t->newExtra = 1;
      } else {
        h264_open(t);
        if (h264_hwable(t) && (t->hw = host_vdec_open())) {
          set_base(t, t->extra, t->nextra);
          host_vdec_config(t->hw, t->extra, t->nextra);
        }
      }
    } else if (d[1] == 1 && t->cc && n > 5) {
      int cts = ((int)((unsigned)d[2] << 24 | d[3] << 16 | d[4] << 8)) >> 8;
      cts = cts < -8000 ? -8000 : cts > 8000 ? 8000 : cts;  // as FP35's H264Utils::GetPTS
      _Bool key = d[0] >> 4 == 1;
      int pts = p->ts + cts;
      if (t->hw) {
        t->draining = t->eof = 0;
        keep(t, d + 5, n - 5, pts, p->ts, 0, key);
        host_vdec_send(t->hw, d + 5, n - 5, pts, key);
      } else {
        if (t->draining) {
          avcodec_flush_buffers(t->cc);
          t->draining = t->eof = 0;
        }
        h264_send(t, d + 5, n - 5, pts, p->ts, key);
      }
    }
  }
  p->vt[3](p);
  return 1;
}

// The pictures Flash Player's decoder hands on are 8 bit 4:2:0, so:
//  - of 4:2:2 only the even rows of the chroma count, and 4:4:4 shows nothing at all, nor does anything of
//    its profile (244), nor more than ten bits (the FFmpeg patch);
//  - ten bits lose two: a - 2 >> 2, and the last pixel of a row (after the SIMD loop) a + 2 >> 2
//    (of the picture as coded, so mostly in what is cropped);
//  - streams that may have fields (the FFmpeg patch flags them) are deinterlaced: each row of the luma is the
//  mean of
//    itself and the next (also below the crop), the chroma stays.
static _Bool h264_convert(H264 *t, AVFrame *f) {
  const AVPixFmtDescriptor *d = av_pix_fmt_desc_get(f->format);
  if (!d || t->cc->profile == 244 || (d->nb_components > 1 && d->log2_chroma_w != 1)) {
    return 0;
  }
  int gray = d->nb_components == 1, deep = d->comp[0].depth - 8,
      lace = !!(f->flags & AV_FRAME_FLAG_INTERLACED);
  if (!gray && d->log2_chroma_h == 0) {
    f->linesize[1] *= 2;
    f->linesize[2] *= 2;
  }
  if (!gray && !deep && !lace) {
    return 1;
  }
  int w = f->width, h = f->height, end = f->crop_left + w == t->cc->coded_width,
      below = t->cc->coded_height - (int)f->crop_top > h, cw = (w + 1) >> 1, ch = (h + 1) >> 1,
      ys = (w + 31) & ~15, cs = (cw + 31) & ~15;
  if (t->room < ys * (h + 1) + 2 * cs * ch) {
    av_free(t->flat);
    t->flat = av_malloc(t->room = ys * (h + 1) + 2 * cs * ch);
  }
  if (!t->flat) {
    t->room = 0;
    return 0;
  }
  uint8_t *out = t->flat;
  for (int p = 0; p < 3; p++) {
    int pw = p ? cw : w, ph = p ? ch : h + (lace && below), st = p ? cs : ys;
    for (int y = 0; y < ph; y++) {
      uint8_t *o = out + y * st;
      if (p && gray) {
        memset(o, 128, pw);
        continue;
      }
      const uint8_t *s = f->data[p] + y * f->linesize[p];
      if (deep > 0) {
        const uint16_t *q = (const uint16_t *)s;
        int half = 1 << (deep - 1);
        for (int x = 0; x < pw; x++) {
          int v = q[x] < half ? 0 : (q[x] - half) >> deep;
          o[x] = v > 255 ? 255 : v;
        }
        if (end) {
          int v = (q[pw - 1] + half) >> deep;
          o[pw - 1] = v > 255 ? 255 : v;
        }
      } else {
        memcpy(o, s, pw);
      }
    }
    if (!p && lace) {
      for (int y = 0; y < ph - 1; y++) {
        uint8_t *a = out + y * st, *b = a + st;
        for (int x = 0; x < pw; x++) {
          a[x] = (a[x] + b[x]) >> 1;
        }
      }
    }
    f->data[p] = out;
    f->linesize[p] = st;
    out += st * ph;
  }
  return 1;
}

// the picture for the player; the desktop's choice of colours from the stream's VUI: 601 for 5 and 6, FCC for
// 4, SMPTE 240M for 7, and 709 for anything else or none
static _Bool h264_picture(H264 *t, VideoFrame *out, int w, int h, uint8_t **planes, int ys, int uvs,
                          int matrix, _Bool full, int pts) {
  // what CreateAndFillVideoFrame reads of a software decoder: its size and its planes
  struct {
    int f0[5], w, h, f28[5];
    uint8_t **planes;
    int ys, uvs, as;
    uint8_t f64;
    int f68[2];
  } inst = {.w = w, .h = h, .planes = planes, .ys = ys, .uvs = uvs};

  memset(out, 0, sizeof *out);
  out->colorspace = matrix == AVCOL_SPC_BT470BG || matrix == AVCOL_SPC_SMPTE170M ? 0
                    : matrix == AVCOL_SPC_SMPTE240M                              ? 2
                    : matrix == AVCOL_SPC_FCC                                    ? 3
                                                                                 : 1;
  out->full = full;
  _Bool ok =
      _ZN10FlashVideo23CreateAndFillVideoFrameERNS_10VideoFrameEP20DecompressorInstancePNS_17VideoClassFactoryEiib(
          out, &inst, t->factory, w, h, 1);
  out->width = w;
  out->height = h;
  out->ts = pts;
  t->width = w;
  t->height = h;
  return ok;
}

static _Bool h264_hwframe(H264 *t, VideoFrame *out) {
  // {time, width, height, NV12, luma stride, chroma stride, U or UV offset, V offset, bytes}
  int i[9], r;
  if (t->eofWanted && !t->held) {
    t->eofWanted = 0;
    t->draining = 1;
    host_vdec_end(t->hw);
  }
  while ((r = host_vdec_take(t->hw, i, air_coro_self())) == 1) {
    int cw = (i[1] + 1) >> 1, ch = (i[2] + 1) >> 1, need = i[8] + (i[3] ? 2 * cw * ch : 0);
    if (t->room < need) {
      av_free(t->flat);
      t->flat = av_malloc(t->room = need);
    }
    if (!t->flat) {
      t->room = 0;
      return 0;
    }
    host_vdec_copy(t->hw, t->flat);
    shown(t, i[0]);
    uint8_t *pl[3] = {t->flat, t->flat + i[6], t->flat + i[7]};
    int uvs = i[5];
    if (i[3]) {
      uint8_t *s = pl[1];
      pl[1] = t->flat + i[8];
      pl[2] = pl[1] + cw * ch;
      uvs = cw;
      for (int y = 0; y < ch; y++) {
        uint8_t *restrict u = pl[1] + y * cw, *restrict v = pl[2] + y * cw, *restrict q = s + y * i[5];
        for (int x = 0; x < cw; x++) {
          u[x] = q[2 * x];
          v[x] = q[2 * x + 1];
        }
      }
    }
    if (i[0] >= t->minTs && h264_picture(t, out, i[1], i[2], pl, i[4], uvs, t->matrix, t->full, i[0])) {
      return 1;
    }
  }
  if (r == 2 && !t->eof) {
    t->eof = 1;
    _ZN10FlashVideo20SyncVideoAdapterBase9NotifyEOFEv(t);
  }
  if (r < 0) {
    if (t->draining && !t->eof) {
      t->eofWanted = 1;
    }
    t->draining = 0;
    h264_software(t);
  }
  return 0;
}

static _Bool h264_getframe(H264 *t, int ts, VideoFrame *out, _Bool b) {
  if (t->hw) {
    if (h264_hwframe(t, out)) {
      return 1;
    }
    if (t->hw) {
      return 0;
    }
  }
  while (t->cc) {
    int r = avcodec_receive_frame(t->cc, t->pic);
    if (r == AVERROR_EOF && t->draining && !t->eof) {
      t->eof = 1;
      _ZN10FlashVideo20SyncVideoAdapterBase9NotifyEOFEv(t);
    }
    if (r == AVERROR(EAGAIN)) {
      if (h264_replay(t)) {
        continue;
      }
      if (t->eofWanted && !t->held) {
        t->eofWanted = 0;
        t->draining = 1;
        avcodec_send_packet(t->cc, 0);
        continue;
      }
    }
    if (r < 0) {
      return 0;
    }
    AVFrame *f = t->pic;
    // the browser has shown it
    if (t->skip) {
      if (f->pts <= t->lastOut) {
        av_frame_unref(f);
        continue;
      }
      t->skip = 0;
    }
    // before the seek point: decoded, not shown
    if (f->pts < t->minTs) {
      av_frame_unref(f);
      continue;
    }
    if (!h264_convert(t, f)) {
      av_frame_unref(f);
      continue;
    }
    _Bool ok = h264_picture(t, out, f->width, f->height, f->data, f->linesize[0], f->linesize[1],
                            f->colorspace, f->color_range == AVCOL_RANGE_JPEG, (int)f->pts);
    av_frame_unref(f);
    if (ok) {
      return 1;
    }
  }
  return 0;
}

// the end of the data: the pictures still held for reordering come out next, then the end is announced
// (h264_getframe)
static void h264_eof(H264 *t) {
  if (!t->cc) {
    _ZN10FlashVideo20SyncVideoAdapterBase9NotifyEOFEv(t);
    return;
  }
  if (!t->draining) {
    t->eofWanted = 1;
  }
  air_coro_soon();
}

static void h264_seek(H264 *t, int ms) {
  _ZN10FlashVideo20SyncVideoAdapterBase4SeekEi(t, ms);
  if (t->hw) {
    drop_all(t);
    if (t->extra) {
      set_base(t, t->extra, t->nextra);
    }
    host_vdec_seek(t->hw, t->minTs);
  } else if (t->cc) {
    if (t->list) {
      drop_all(t);
      av_free(t->extra);
      t->extra = av_malloc(t->nbase);
      memcpy(t->extra, t->base, t->nextra = t->nbase);
      t->newExtra = 1;
    }
    avcodec_flush_buffers(t->cc);
  }
  t->draining = t->eof = t->eofWanted = t->held = t->skip = 0;
  t->lastOut = INT32_MIN;
}

static _Bool h264_name(H264 *t, void *s) {
  _ZN11FlashStringaSEPKc(s, "H.264");
  return 1;
}

static _Bool h264_decompress(H264 *t, Payload *p, VideoFrame *f) {
  return 0;
}

static _Bool h264_init(H264 *t) {
  return 1;
}

static void *h264_new(void *player) {
  static void *vt[27];
  if (!vt[0]) {
    memcpy(vt, _ZTVN10FlashVideo17SorensonSWAdapterE + 2, sizeof vt);
    vt[0] = h264_d1;
    vt[1] = h264_d0;
    vt[6] = h264_consume;
    vt[8] = h264_eof;
    vt[12] = h264_seek;
    vt[15] = h264_getframe;
    vt[23] = h264_name;
    vt[24] = h264_decompress;
    vt[25] = h264_init;
    vt[26] = 0;
    av_log_set_level(AV_LOG_QUIET);
  }
  H264 *t = SysNew(sizeof *t);
  _ZN10FlashVideo20SyncVideoAdapterBaseC2EP8CTPlayer(t, player);
  t->vt = vt;
  t->pkt = av_packet_alloc();
  t->pic = av_frame_alloc();
  t->lastOut = INT32_MIN;
  return t;
}

void *air_orig_CreateAsyncDecoder(void *factory, int codec, int audio);

void *_ZN21VideoClassFactoryImpl18CreateAsyncDecoderEN10FlashVideo11VideoCodecsENS0_11AudioCodecsE(
    void *factory, int codec, int audio) {
  void *d = air_orig_CreateAsyncDecoder(factory, codec, audio);
  return d || codec != 7 || audio != 2048 ? d : h264_new(0);
}

// AsyncAVDecoder::GetCapabilities {video codecs 0, room 4, count 8, audio codecs 12, ...}: H.264 as well
_Bool air_orig_AVGetCapabilities(void *t, void *factory, void *caps);

_Bool _ZN10FlashVideo14AsyncAVDecoder15GetCapabilitiesEPNS_17VideoClassFactoryERNS_13IVideoDecoder12CapabilitiesE(
    void *t, void *factory, void *caps) {
  _Bool r = air_orig_AVGetCapabilities(t, factory, caps);
  int *c = caps;
  if (c[1] > c[2]) {
    ((int *)c[0])[c[2]] = 7;
  }
  c[2]++;
  return r;
}

// ---------------------------------------------------------------- AAC
// CSound {descriptor 0, ?, sample count 8, samples 12, data length 16, delay 20, ...}
typedef struct {
  int desc, f4, count;
  uint8_t *samples;
  int len, delay;
} CSound;

// CSoundDecomp: `hist` is the last 32 stereo samples, `pos` where the output is between the newest two, in
// units of the two rates. The rest and the four functions below are FP35's CAACDecomp with FFmpeg in
// CAADecoder's place
typedef struct {
  int rate, ch, n;
} Info;

enum { ROOM = 0x60000 / 4 };

typedef struct {
  void **vt;
  double pos __attribute__((packed, aligned(4)));
  int idx;
  float hist[64];
  void *data;
  CSound *snd;
  float *bank;
  void *player;
  AVCodecContext *cc;
  AVPacket *pkt;
  AVFrame *pic;
  uint8_t *config;
  int nconfig;
  _Bool ready, first;
  int delay, bankRate, ninfo;
  Info info[16];
  int used;
  float *buf;
} Aac;

_Static_assert(__builtin_offsetof(Aac, hist) == 16 && __builtin_offsetof(Aac, player) == 284, "CSoundDecomp");
extern void *_ZTV12CSoundDecomp[];
void *_ZN12CSoundDecompD2Ev(void *t);
int _ZNK12CSoundDecomp16GetResamplePhaseEi(void *t, int rate);
void _ZN12CSoundDecomp12createFilterEddi(void *t, double out, double in, int phases);
void _ZN12CSoundDecomp6filterEPKfRfS2_(void *t, const float *bank, float *l, float *r);

static void *aac_d1(Aac *t) {
  avcodec_free_context(&t->cc);
  av_packet_free(&t->pkt);
  av_frame_free(&t->pic);
  av_freep(&t->config);
  av_freep(&t->buf);
  return _ZN12CSoundDecompD2Ev(t);
}

static void aac_d0(Aac *t) {
  aac_d1(t);
  SysDelete(t);
}

static int aac_frame(Aac *t, const uint8_t *d, int n) {
  if (n <= 0 || av_new_packet(t->pkt, n)) {
    return 0;
  }
  memcpy(t->pkt->data, d, n);
  int r = avcodec_send_packet(t->cc, t->pkt);
  av_packet_unref(t->pkt);
  int sum = 0;
  while (r >= 0 && avcodec_receive_frame(t->cc, t->pic) >= 0) {
    AVFrame *f = t->pic;
    int ch = f->ch_layout.nb_channels, out = ch > 2 ? 2 : ch, k = f->nb_samples;
    if (t->ninfo < 16 && ch > 0 && t->used + k * out <= ROOM) {
      float **p = (float **)f->extended_data, *o = t->buf + t->used;
      // Adobe's decoder has no half window yet
      if (t->first) {
        for (int c = 0; c < ch; c++) {
          memset(p[c], 0, k * sizeof(float));
        }
      }
      t->first = 0;
      if (ch <= 2) {
        for (int i = 0; i < k; i++) {
          for (int c = 0; c < ch; c++) {
            *o++ = p[c][i] * 32768.f;
          }
        }
      } else {
        // Flash's fold-down, measured on the projector: the channels count as centre, front pair, surrounds
        // (4: one at the back), LFE (6 and 8) in the order they're coded, whatever layout the file declares;
        // scaled so it can't clip
        float g[2][8] = {0}, sum = 0;
        if (ch > 8) {
          ch = 8;
        }
        for (int c = 0; c < ch; c++) {
          float v = !c ? .70710678f : c < 3 ? 1 : c == ch - 1 && (ch == 6 || ch == 8) ? .35355339f : .5f;
          _Bool both = !c || c == ch - 1 && !(ch & 1);
          if (both || c & 1) {
            g[0][c] = v;
          }
          if (both || !(c & 1)) {
            g[1][c] = v;
          }
          sum += g[0][c];
        }
        for (int i = 0; i < k; i++) {
          for (int s = 0; s < 2; s++) {
            float v = 0;
            for (int c = 0; c < ch; c++) {
              v += p[c][i] * g[s][c];
            }
            *o++ = v / sum * 32768.f;
          }
        }
      }
      t->used += k * out;
      t->info[t->ninfo++] = (Info){f->sample_rate, out, k};
    }
    av_frame_unref(f);
  }
  if (!t->ninfo) {
    return 0;
  }
  for (int i = 0; i < t->ninfo; i++) {
    sum += t->info[i].n;
  }
  int rate = t->info[0].rate;
  if (rate != t->bankRate) {
    t->bankRate = rate;
    int ph = _ZNK12CSoundDecomp16GetResamplePhaseEi(t, rate);
    if (ph > 0) {
      _ZN12CSoundDecomp12createFilterEddi(t, 44100, rate, ph);
    }
  }
  return sum;
}

static void aac_setup(Aac *t, CSound *s, _Bool reset, _Bool b) {
  if (reset) {
    t->used = t->ninfo = 0;
    memset(t->hist, 0, sizeof t->hist);
    t->idx = 0;
    t->pos = 0;
  }
  uint8_t *d = s->samples;
  int n = s->len;
  if (!d) {
    return;
  }
  if (d[0] == 0) {  // AudioSpecificConfig
    s->count = 1;
    if (t->ready && t->nconfig == n && !memcmp(d, t->config, n)) {
      return;
    }
    t->ready = 0;
    t->bankRate = 0;
    if (t->bank) {
      SysDelete(t->bank);
      t->bank = 0;
    }
    av_freep(&t->config);
    t->config = av_malloc(n);
    memcpy(t->config, d, t->nconfig = n);
    avcodec_free_context(&t->cc);
    t->cc = avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_AAC));
    t->cc->extradata = av_mallocz(n + AV_INPUT_BUFFER_PADDING_SIZE);
    memcpy(t->cc->extradata, d + 1, t->cc->extradata_size = n - 1);
    AVDictionary *o = 0;
    av_dict_set(&o, "channel_order", "coded", 0);
    int e = avcodec_open2(t->cc, t->cc->codec, &o);
    av_dict_free(&o);
    if (e < 0) {
      avcodec_free_context(&t->cc);
      return;
    }
    t->delay = s->delay;
    t->ready = t->first = 1;
  } else if (d[0] == 1) {  // a raw frame
    if (!t->ready) {
      s->count = 1;
      return;
    }
    int k = aac_frame(t, d + 1, n - 1);
    if (k) {
      s->count = (int)((long long)k * 44100 / t->info[t->ninfo - 1].rate);
    }
  }
}

static int clamp16(float v) {
  long r = __builtin_lrintf(v);
  return r < -32768 ? -32768 : r > 32767 ? 32767 : (int)r;
}

static int aac_read(Aac *t, short *out, int want) {
  if (!t->ready) {
    return 0;
  }
  float *d = t->buf;
  int left = want;
  double rate = t->info[0].rate,
         scale = 2.2675736961451248e-05 * _ZNK12CSoundDecomp16GetResamplePhaseEi(t, t->info[0].rate);
  while (t->ninfo > 0 && left > 0) {
    int ch = t->info[0].ch, n = t->info[0].n;
    while (n > 0 && left > 0) {
      while (n > 0 && t->pos >= 0) {
        t->pos -= 44100;
        int i = (t->idx++ & 31) * 2;
        t->hist[i] = d[0];
        t->hist[i + 1] = d[ch - 1];
        d += ch;
        n--;
      }
      if (!(t->pos < 0)) {
        continue;
      }
      float l, r;
      if (scale != 0 && t->bank) {
        _ZN12CSoundDecomp6filterEPKfRfS2_(t, t->bank + 32 * __builtin_lrint((t->pos + 44100) * scale), &l,
                                          &r);
      } else {
        int i = (t->idx & 31) * 2;
        l = t->hist[i];
        r = t->hist[i + 1];
      }
      if (out) {
        *out++ = (short)clamp16(l);
        *out++ = (short)clamp16(r);
      }
      left--;
      t->pos += rate;
    }
    if (n) {
      t->info[0].n = n;
    } else {
      memmove(t->info, t->info + 1, --t->ninfo * sizeof *t->info);
    }
  }
  t->used -= d - t->buf;
  if (t->used < 0) {
    t->used = 0;
  }
  memmove(t->buf, d, t->used * sizeof *d);
  return want - left;
}

static int aac_decompress(Aac *t, short *out, int n, int *ts) {
  if (n < 0) {
    n = 0;
  }
  if (!out) {
    t->delay += n;
    return n;
  }
  if (t->delay) {
    t->delay -= aac_read(t, 0, t->delay);
  }
  if (t->delay > 0) {
    return 0;
  }
  int r = aac_read(t, out, n);
  t->delay = 0;
  return r;
}

static void *aac_vt[15];

static void *aac_new(void) {
  if (!aac_vt[0]) {
    memcpy(aac_vt, _ZTV12CSoundDecomp + 2, sizeof aac_vt);
    aac_vt[0] = aac_setup;
    aac_vt[2] = aac_decompress;
    aac_vt[9] = aac_d1;
    aac_vt[10] = aac_d0;
    av_log_set_level(AV_LOG_QUIET);
  }
  Aac *t = SysNew(sizeof *t);
  t->vt = aac_vt;
  t->pkt = av_packet_alloc();
  t->pic = av_frame_alloc();
  t->buf = av_mallocz(ROOM * 4 + 64);
  return t;
}

void *air_orig_CreateCoreSoundDecompressor(int fmt);

void *_Z27CreateCoreSoundDecompressori(int fmt) {
  return fmt >> 4 == 10 ? aac_new() : air_orig_CreateCoreSoundDecompressor(fmt);
}

// DecompressorList {CorePlayer*, one decoder per format}: AAC shares Speex's place, since a stream has one or
// the other
void *air_orig_DecompressorSelect(void **list, int fmt, _Bool create);

void *_ZN16DecompressorList6SelectEib(void **list, int fmt, _Bool create) {
  int f = fmt >> 4;
  Aac *d = list[5];
  if (d && create && (f == 10 ? d->vt != aac_vt : f == 11 && d->vt == aac_vt)) {
    ((void (*)(void *))d->vt[10])(d);
    list[5] = d = 0;
  }
  if (f != 10) {
    return air_orig_DecompressorSelect(list, fmt, create);
  }
  if (!d && create) {
    list[5] = d = aac_new();
  }
  return d;
}

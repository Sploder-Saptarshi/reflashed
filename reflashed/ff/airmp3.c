// MP3 as desktop Flash Player decodes it. AIR for iOS has libmad (fixed point, and no last frame: it wants
// bytes of a next one); Flash Player 35 has a floating point decoder behind the same PlatformMp3Decoder
// class. This is that class over FFmpeg's mp3float (with ff/ffmpeg.patch): the framing rules below are Flash
// Player's (CMpegBitStream::DoSync).
#include <stdint.h>
#include <string.h>
#include "libavcodec/avcodec.h"
#include "libavutil/channel_layout.h"
#include "libavutil/mem.h"

// what the last sync found; SEARCH: no frame yet, MORE: the next one isn't whole
enum { OK, SEARCH, LOST, MORE, END };

typedef struct {  // in place of AIR's object, which is larger
  AVCodecContext *cc;
  AVPacket *pkt;
  AVFrame *pic;
  uint8_t *buf;
  int n, state;
  _Bool eof;
  uint32_t sync;
} Mp3;

#define ROOM 8192
#define SAME 0xfffe0c00u  // sync, version, layer and rate stay the same throughout a stream

static uint32_t be32(const uint8_t *d) {
  return (uint32_t)d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3];
}

// bytes in the frame, 0 for no header
static int frame(uint32_t h, int *samples, int *rate, int *ch) {
  static const uint16_t kbps[2][15] = {{0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
                                       {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160}};
  static const uint16_t hz[3] = {44100, 48000, 32000};
  int ver = h >> 19 & 3, b = h >> 12 & 15, r = h >> 10 & 3;
  if (h >> 21 != 0x7ff || (h >> 17 & 3) != 1 || ver == 1 || !b || b == 15 || r == 3) {
    return 0;
  }
  *rate = hz[r] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
  *samples = ver == 3 ? 1152 : 576;
  *ch = (h >> 6 & 3) == 3 ? 1 : 2;
  return *samples / 8 * kbps[ver != 3][b] * 1000 / *rate + (h >> 9 & 1);
}

static void drop(Mp3 *t, int n) {
  memmove(t->buf, t->buf + n, t->n -= n);
}

static int sync(Mp3 *t) {
  int len, s, r, c;
  if (t->state == END) {
    return END;
  }
  _Bool going = t->state == OK || t->state == MORE;
  if (t->n < 4) {
    t->state = going ? MORE : SEARCH;
  } else if (going) {
    uint32_t h = be32(t->buf);
    if ((h & SAME) != t->sync || !(len = frame(h, &s, &r, &c))) {
      t->state = LOST;
    } else if (t->n - 4 >= len) {
      t->state = (be32(t->buf + len) & SAME) == t->sync ? OK : LOST;
    } else {
      t->state = t->n >= len ? OK : MORE;
    }
  } else {  // a stream starts with two headers a frame apart
    int i = 0;
    t->state = SEARCH;
    for (; t->n - i >= 4; i++) {
      uint32_t h = be32(t->buf + i);
      if (!(len = frame(h, &s, &r, &c))) {
        continue;
      }
      if (t->n - i - 4 < len) {
        break;
      }
      if (!((h ^ be32(t->buf + i + len)) & SAME)) {
        t->sync = h & SAME;
        t->state = OK;
        break;
      }
    }
    drop(t, i);
  }
  if (t->eof && (t->state == SEARCH || t->state == MORE)) {
    t->state = END;
  }
  return t->state;
}

void _ZN18PlatformMp3Decoder4InitEv(Mp3 *t) {
  t->n = 0;
  t->eof = 0;
  t->state = SEARCH;
  t->sync = 0;
  if (t->cc) {
    avcodec_flush_buffers(t->cc);
  }
}

Mp3 *_ZN18PlatformMp3DecoderC1Ev(Mp3 *t) {
  memset(t, 0, sizeof *t);
  t->cc = avcodec_alloc_context3(avcodec_find_decoder_by_name("mp3float"));
  t->cc->err_recognition = AV_EF_CRCCHECK | AV_EF_EXPLODE;
  t->cc->thread_count = 1;
  if (avcodec_open2(t->cc, t->cc->codec, 0) < 0) {
    avcodec_free_context(&t->cc);
  }
  t->pkt = av_packet_alloc();
  t->pic = av_frame_alloc();
  t->buf = av_malloc(ROOM);
  t->state = SEARCH;
  return t;
}

Mp3 *_ZN18PlatformMp3DecoderD1Ev(Mp3 *t) {
  avcodec_free_context(&t->cc);
  av_packet_free(&t->pkt);
  av_frame_free(&t->pic);
  av_freep(&t->buf);
  return t;
}

void _ZN18PlatformMp3Decoder6FinishEv(Mp3 *t) {
  (void)t;
}

int _ZN18PlatformMp3Decoder6RefillEiPh(Mp3 *t, int n, const uint8_t *d) {
  if (n > ROOM - t->n) {
    n = ROOM - t->n;
  }
  if (n <= 0) {
    return 0;
  }
  memcpy(t->buf + t->n, d, n);
  t->n += n;
  return n;
}

void _ZN18PlatformMp3Decoder23SourceBufferReallocatedEPKhiPh(Mp3 *t, const uint8_t *o, int n, uint8_t *d) {
  (void)t;
  (void)o;
  (void)n;
  (void)d;
}

_Bool _ZN18PlatformMp3Decoder16IsSrcBufferInUseEPKhj(Mp3 *t, const uint8_t *d, unsigned n) {
  (void)t;
  (void)d;
  (void)n;
  return 0;
}

// 0: a frame; 1: needs more data; 2: lost the stream; 4: at the end; 3: broken
int _ZN18PlatformMp3Decoder6DecodeEPhiPiS1_S1_(Mp3 *t, short *out, int room, int *written, int *rate,
                                               int *ch) {
  int samples, r, c, s = sync(t);
  *written = 0;
  if (s == SEARCH || s == MORE) {
    return 1;
  }
  if (s != OK) {
    t->eof = 1;
    if (s == LOST && t->cc) {
      avcodec_flush_buffers(t->cc);
    }
    return s;
  }
  int len = frame(be32(t->buf), &samples, &r, &c), size = samples * c * 2;
  if (room < size || !t->cc) {
    return 3;
  }
  _Bool ok = 0;
  if (!av_new_packet(t->pkt, len)) {
    memcpy(t->pkt->data, t->buf, len);
    ok = avcodec_send_packet(t->cc, t->pkt) >= 0 && avcodec_receive_frame(t->cc, t->pic) >= 0 &&
         t->pic->nb_samples == samples && t->pic->ch_layout.nb_channels == c;
    av_packet_unref(t->pkt);
  }
  float **p = (float **)t->pic->extended_data;
  // whole numbers already
  if (ok) {
    for (int i = 0; i < samples; i++) {
      for (int k = 0; k < c; k++) {
        *out++ = (short)(p[k][i] * 32768.f);
      }
    }
  } else {
    memset(out, 0, size);
  }
  av_frame_unref(t->pic);
  drop(t, len);
  *written = size;
  *rate = r;
  *ch = c;
  return 0;
}

// CMp3Decomp::GetDecompressedData's call to Decode comes through here (tools/air/irpatch.txt): Flash Player
// tops the decoder up before each frame, so that it sees the next header; AIR did so only when the decoder
// ran dry. CMp3Decomp: offset 296 is the position in the source, 328 the source
int air_mp3_decode(Mp3 *t, short *out, int room, int *written, int *rate, int *ch, uint8_t *d, int len) {
  int *pos = (int *)(d + 296);
  *pos += _ZN18PlatformMp3Decoder6RefillEiPh(t, len - *pos, *(uint8_t **)(d + 328) + *pos);
  return _ZN18PlatformMp3Decoder6DecodeEPhiPiS1_S1_(t, out, room, written, rate, ch);
}

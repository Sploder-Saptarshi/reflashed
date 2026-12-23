// AAC for AIR's sound, decoded by FFmpeg (native/build/ffmpeg.sh): a CSoundDecomp, next to AIR's own for MP3
// (see h264.c).
#include <stdint.h>
#include <string.h>
#include "libavcodec/avcodec.h"
#include "libavutil/channel_layout.h"
#include "libavutil/mem.h"
#include "../air-names.h"

void *SystemNew(unsigned long n, int opts);  // opts 1: zeroed
void SystemDelete(void *p);
#define SysNew(n) SystemNew(n, 1)
#define SysDelete SystemDelete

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
extern void *CSoundDecomp_vtable[];
void *CSoundDecomp_destroyBase(void *t);
int CSoundDecomp_GetResamplePhase(void *t, int rate);
void CSoundDecomp_createFilter(void *t, double out, double in, int phases);
void CSoundDecomp_filter(void *t, const float *bank, float *l, float *r);

static void *aac_d1(Aac *t) {
  avcodec_free_context(&t->cc);
  av_packet_free(&t->pkt);
  av_frame_free(&t->pic);
  av_freep(&t->config);
  av_freep(&t->buf);
  return CSoundDecomp_destroyBase(t);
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
    int ph = CSoundDecomp_GetResamplePhase(t, rate);
    if (ph > 0) {
      CSoundDecomp_createFilter(t, 44100, rate, ph);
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
         scale = 2.2675736961451248e-05 * CSoundDecomp_GetResamplePhase(t, t->info[0].rate);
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
        CSoundDecomp_filter(t, t->bank + 32 * __builtin_lrint((t->pos + 44100) * scale), &l, &r);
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
    memcpy(aac_vt, CSoundDecomp_vtable + 2, sizeof aac_vt);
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

void *CreateCoreSoundDecompressor(int fmt) {
  return fmt >> 4 == 10 ? aac_new() : air_orig_CreateCoreSoundDecompressor(fmt);
}

// DecompressorList {CorePlayer*, one decoder per format}: AAC shares Speex's place, since a stream has one or
// the other
void *air_orig_DecompressorSelect(void **list, int fmt, _Bool create);

void *DecompressorList_Select(void **list, int fmt, _Bool create) {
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

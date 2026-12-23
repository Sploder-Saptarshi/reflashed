// H.264 publishing: NetStream.videoStreamSettings = new H264VideoStreamSettings(), as Flash Player 11 has it
// on the desktop.
//
// AIR's phones have only the property, empty: every published camera is Sorenson H.263. The video goes to the
// browser's encoder here (WebCodecs, host_venc_* in src/player/host/media/video-encoder.ts) and comes back as
// FLV tag bodies for the same messages: an AVC sequence header, then the pictures. The encoder answers later,
// so a message is about a picture seen before; its time is the picture's. Where the browser has no encoder
// for it, Sorenson goes out as before. SorensonVideoCompressor::CreateVideoMessage, HaveMessage and the
// destructors' notes come from native/retarget/ir-patches.txt.
#include "../../air-names.h"

#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
#define AT(T, p, o) (*(T *)((char *)(p) + (o)))
#define NSO_KIND 81  // ScriptObject: native type (16 NetStream)
#define NSO_NATIVE 44  // NetStreamObject: the native ScriptObject {.. auxiliary data 44 {.. NetStream 28}}
#define NS_COMPRESSOR 152  // NetStream: SorensonVideoCompressor*
#define SC_CORE 12  // SorensonVideoCompressor: CorePlayer*
#define VT_CLOCK 552  // CorePlayer: the time messages carry
#define H264_PROFILE 44  // H264VideoStreamSettings: its strings
#define H264_LEVEL 48

// camera: {key frame interval, bandwidth, .., .., quality}
typedef struct {
  int *camera, w, h;
  float fps;
  const void *pixels;
  int bytes;
} VideoState;

struct utf8 {
  const char *s;
  int n;
};

IMPORT("host_venc_frame")
int host_venc_frame(void *who, const char *profile, const char *level, const VideoState *v, int interval,
                    int bandwidth, int quality, int time);
// the size of the next message, 0 none, -1 no encoder
IMPORT("host_venc_next") int host_venc_next(void *who, int *time);
IMPORT("host_venc_take") void host_venc_take(void *who, unsigned char *to);
IMPORT("host_venc_close") void host_venc_close(void *who);

void *air_orig_CreateVideoMessage(void *c, VideoState *v, int *q);
void *SystemNew(unsigned long n, int opts);
void SystemDelete(void *p);
void *TCMessage_construct(void *m, unsigned n);
void TCMessage_setMsgLen(void *m, unsigned n);
void TCMessage_setMsgTime(void *m, unsigned t);
// memory whose objects live, as if they were on the stack
void *GC_AllocRCRoot(void *gc, unsigned long n);
void *StUTF8String_construct(struct utf8 *u, void *str);
void *StUTF8String_destroy(struct utf8 *u);
extern void *H264VideoStreamSettingsObject_vtable[];

// the settings of each NetStream that has some; forgotten when the NetStream goes (its two words of root
// stay)
typedef struct Pub {
  struct Pub *next;
  char *stream;
  char **settings;
} Pub;

static Pub *pubs;

static Pub *find(char *stream) {
  Pub *p = pubs;
  while (p && p->stream != stream) {
    p = p->next;
  }
  return p;
}

void NetStreamObject_set_videoStreamSettings(char *s, char *settings) {
  Pub *p = find(s);
  if (!p) {
    if (!settings) {
      return;
    }
    p = SystemNew(sizeof *p, 1);
    // GCBlockHeader: GC*
    p->settings = GC_AllocRCRoot(*(void **)(((unsigned)s & ~4095u) + 8), 8);
    p->stream = s;
    p->next = pubs;
    pubs = p;
  }
  p->settings[0] = settings;
}

void *NetStreamObject_get_videoStreamSettings(char *s) {
  Pub *p = find(s);
  return p ? p->settings[0] : 0;
}

void reflashed_netstream_gone(char *s) {
  for (Pub **at = &pubs; *at; at = &(*at)->next) {
    if ((*at)->stream == s) {
      Pub *p = *at;
      p->settings[0] = 0;
      *at = p->next;
      SystemDelete(p);
      return;
    }
  }
}

// the H.264 settings of the NetStream this compressor works for
static char *settings_of(void *c) {
  for (Pub *p = pubs; p; p = p->next) {
    char *o = p->settings[0];
    if (!o || AT(void **, o, 0) != H264VideoStreamSettingsObject_vtable + 2) {
      continue;
    }
    char *so = AT(char *, p->stream, NSO_NATIVE);
    if (!so || AT(unsigned char, so, NSO_KIND) != 16) {
      continue;
    }
    char *aux = (char *)(AT(unsigned, so, 44) & ~1u), *ns = aux ? AT(char *, aux, 28) : 0;
    if (ns && AT(void *, ns, NS_COMPRESSOR) == c) {
      return o;
    }
  }
  return 0;
}

// the compressor that is asked again for what else it has, not to look at the picture once more
static void *more;

_Bool VideoCompressor_HaveMessage(void *c) {
  int t;
  if (!pubs || host_venc_next(c, &t) <= 0) {
    return 0;
  }
  more = c;
  return 1;
}

void *SorensonVideoCompressor_CreateVideoMessage(void *c, VideoState *v, int *q) {
  char *o = pubs ? settings_of(c) : 0;
  int again = more == c, t = 0;
  more = 0;
  if (!o) {
    return air_orig_CreateVideoMessage(c, v, q);
  }
  if (!again) {
    if (!v->pixels) {
      return 0;
    }
    char *core = AT(char *, c, SC_CORE);
    int now = ((int (*)(void *))AT(void **, core, 0)[VT_CLOCK / 4])(core);
    struct utf8 p, l;
    StUTF8String_construct(&p, AT(void *, o, H264_PROFILE));
    StUTF8String_construct(&l, AT(void *, o, H264_LEVEL));
    int ok = host_venc_frame(c, p.s, l.s, v, v->camera[0], v->camera[1], v->camera[4], now);
    StUTF8String_destroy(&l);
    StUTF8String_destroy(&p);
    if (!ok) {
      return air_orig_CreateVideoMessage(c, v, q);
    }
    *q = v->camera[4];
  }
  int n = host_venc_next(c, &t);
  if (n <= 0) {
    return 0;
  }
  char *m = SystemNew(40, 1);
  TCMessage_construct(m, n);
  TCMessage_setMsgLen(m, n);
  m[24] = 9;
  TCMessage_setMsgTime(m, t);
  host_venc_take(c, AT(unsigned char *, m, 36));
  return m;
}

void reflashed_compressor_gone(void *c) {
  if (pubs) {
    host_venc_close(c);
  }
}

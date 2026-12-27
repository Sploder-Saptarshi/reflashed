// H.264 publishing: NetStream.videoStreamSettings = new H264VideoStreamSettings(), as Flash Player 11 has it
// on the desktop.
//
// AIR's phones have only the property, empty: every published camera is Sorenson H.263. The video goes to the
// browser's encoder here (WebCodecs, host_venc_* in src/player/host/media/video-encoder.ts) and comes back as
// FLV tag bodies for the same messages: an AVC sequence header, then the pictures. The encoder answers later,
// so a message is about a picture seen before; its time is the picture's. Where the browser has no encoder
// for it, Sorenson goes out as before. SorensonVideoCompressor::CreateVideoMessage, HaveMessage and the
// destructors' notes come from native/retarget/ir-patches.txt.
#include <stddef.h>
#include "../../air_names.h"
#include "../fields.h"
#include "../utf8_string.h"

#define IMPORT(name) __attribute__((import_module("env"), import_name(name)))

// NetStreamObject: its native ScriptObject {type, auxiliary data (bit 0 is a flag) {NetStream}}
#define STREAM_NATIVE 44
#define NATIVE_AUXILIARY 44
#define NATIVE_TYPE 81
#define AUXILIARY_NET_STREAM 28

enum { NET_STREAM_TYPE = 16 };

#define NET_STREAM_COMPRESSOR 152  // SorensonVideoCompressor*
#define COMPRESSOR_PLAYER 12

enum { CLOCK_FUNCTION = 138 };  // CorePlayer's virtual functions: the time messages carry

// H264VideoStreamSettings: its strings
#define SETTINGS_PROFILE 44
#define SETTINGS_LEVEL 48
// TCMessage
#define MESSAGE_TYPE 24
#define MESSAGE_BODY 36
#define MESSAGE_SIZE 40

enum { VIDEO_MESSAGE = 9 };

#define GC_BLOCK(object) ((char *)((unsigned)(object) & ~4095u))  // GCBlockHeader
#define BLOCK_GC 8

typedef struct {
  int key_frame_interval, bandwidth, unused[2], quality;
} CameraSettings;

typedef struct {
  const CameraSettings *camera;
  int width, height;
  float frame_rate;
  const void *pixels;
  int bytes;
} VideoState;

// 0: there is no encoder for it
IMPORT("host_venc_frame")
int host_venc_frame(void *compressor, const char *profile, const char *level, const VideoState *video,
                    int key_frame_interval, int bandwidth, int quality, int time);
// The size of the next message; 0 none, -1 no encoder
IMPORT("host_venc_next") int host_venc_next(void *compressor, int *time);
IMPORT("host_venc_take") void host_venc_take(void *compressor, unsigned char *body);
IMPORT("host_venc_close") void host_venc_close(void *compressor);

void *air_orig_CreateVideoMessage(void *compressor, VideoState *video, int *quality);
void *SystemNew(unsigned long size, int options);
void SystemDelete(void *memory);
void *TCMessage_construct(void *message, unsigned size);
void TCMessage_setMsgLen(void *message, unsigned length);
void TCMessage_setMsgTime(void *message, unsigned time);
// Memory whose objects live, as if they were on the stack
void *GC_AllocRCRoot(void *gc, unsigned long size);
extern void *H264VideoStreamSettingsObject_vtable[];

// A NetStream whose videoStreamSettings were set
typedef struct Publisher {
  struct Publisher *next;
  void *stream;  // NetStreamObject
  void **settings;  // in the garbage collector's roots: the two words stay when the NetStream goes
} Publisher;

static Publisher *publishers;

static Publisher *find(void *stream) {
  Publisher *publisher = publishers;
  while (publisher && publisher->stream != stream) {
    publisher = publisher->next;
  }
  return publisher;
}

static Publisher *add(void *stream) {
  Publisher *publisher = SystemNew(sizeof *publisher, 1);
  publisher->settings = GC_AllocRCRoot(FIELD(GC_BLOCK(stream), BLOCK_GC, void *), 2 * sizeof(void *));
  publisher->stream = stream;
  publisher->next = publishers;
  return publishers = publisher;
}

void NetStreamObject_set_videoStreamSettings(void *stream, void *settings) {
  Publisher *publisher = find(stream);
  if (!publisher && settings) {
    publisher = add(stream);
  }
  if (publisher) {
    publisher->settings[0] = settings;
  }
}

void *NetStreamObject_get_videoStreamSettings(void *stream) {
  Publisher *publisher = find(stream);
  return publisher ? publisher->settings[0] : NULL;
}

void reflashed_netstream_gone(void *stream) {
  for (Publisher **link = &publishers; *link; link = &(*link)->next) {
    if ((*link)->stream == stream) {
      Publisher *publisher = *link;
      publisher->settings[0] = NULL;
      *link = publisher->next;
      SystemDelete(publisher);
      return;
    }
  }
}

static _Bool is_h264(void *settings) {
  return settings && FIELD(settings, 0, void **) == H264VideoStreamSettingsObject_vtable + 2;
}

static void *compressor_of(void *stream) {
  void *native = FIELD(stream, STREAM_NATIVE, void *);
  if (!native || FIELD(native, NATIVE_TYPE, unsigned char) != NET_STREAM_TYPE) {
    return NULL;
  }
  void *auxiliary = (void *)(FIELD(native, NATIVE_AUXILIARY, unsigned) & ~1u);
  void *net_stream = auxiliary ? FIELD(auxiliary, AUXILIARY_NET_STREAM, void *) : NULL;
  return net_stream ? FIELD(net_stream, NET_STREAM_COMPRESSOR, void *) : NULL;
}

// The H.264 settings of the NetStream this compressor works for
static void *settings_of(void *compressor) {
  for (Publisher *publisher = publishers; publisher; publisher = publisher->next) {
    if (is_h264(publisher->settings[0]) && compressor_of(publisher->stream) == compressor) {
      return publisher->settings[0];
    }
  }
  return NULL;
}

typedef int (*VirtualFunction)(void *object);

static int message_time(void *compressor) {
  void *player = FIELD(compressor, COMPRESSOR_PLAYER, void *);
  VirtualFunction *functions = FIELD(player, 0, VirtualFunction *);
  return functions[CLOCK_FUNCTION](player);
}

static _Bool encode(void *compressor, void *settings, const VideoState *video) {
  const CameraSettings *camera = video->camera;
  int time = message_time(compressor);
  StUTF8String profile, level;
  StUTF8String_construct(&profile, FIELD(settings, SETTINGS_PROFILE, void *));
  StUTF8String_construct(&level, FIELD(settings, SETTINGS_LEVEL, void *));
  int encodes = host_venc_frame(compressor, profile.text, level.text, video, camera->key_frame_interval,
                                camera->bandwidth, camera->quality, time);
  StUTF8String_destroy(&level);
  StUTF8String_destroy(&profile);
  return encodes != 0;
}

static void *next_message(void *compressor) {
  int time = 0;
  int size = host_venc_next(compressor, &time);
  if (size <= 0) {
    return NULL;
  }
  void *message = SystemNew(MESSAGE_SIZE, 1);
  TCMessage_construct(message, size);
  TCMessage_setMsgLen(message, size);
  FIELD(message, MESSAGE_TYPE, char) = VIDEO_MESSAGE;
  TCMessage_setMsgTime(message, time);
  host_venc_take(compressor, FIELD(message, MESSAGE_BODY, unsigned char *));
  return message;
}

// The compressor that is asked again for what else it has, not to look at the picture once more
static void *has_more;

_Bool VideoCompressor_HaveMessage(void *compressor) {
  int time;
  if (!publishers || host_venc_next(compressor, &time) <= 0) {
    return 0;
  }
  has_more = compressor;
  return 1;
}

void *SorensonVideoCompressor_CreateVideoMessage(void *compressor, VideoState *video, int *quality) {
  void *settings = publishers ? settings_of(compressor) : NULL;
  _Bool is_asked_again = has_more == compressor;
  has_more = NULL;
  if (!settings) {
    return air_orig_CreateVideoMessage(compressor, video, quality);
  }
  if (!is_asked_again) {
    if (!video->pixels) {
      return NULL;
    }
    if (!encode(compressor, settings, video)) {
      return air_orig_CreateVideoMessage(compressor, video, quality);
    }
    *quality = video->camera->quality;
  }
  return next_message(compressor);
}

void reflashed_compressor_gone(void *compressor) {
  if (publishers) {
    host_venc_close(compressor);
  }
}

// AudioToolbox for the browser: Audio Session and Audio Queue output, played through Web Audio by the host.
// An output queue's enqueued buffers go to the host at once, and each goes back to the app through its
// callback, to be refilled, when it has been heard, as Core Audio does on its own thread: the app takes that
// for the sound's position, and video follows it. fw_audio_poll() runs from fw_tick on every turn of the
// host's event loop. An input queue's buffers are filled from the page's microphone (src/player/capture) as
// its sound arrives.
#include "fw.h"

int host_audio_open(double rate, int channels);  // -> host stream id
// fmt: 0 = s16, 1 = f32, 2 = s32, 3 = u8 (interleaved)
void host_audio_write(int id, const void *p, int frames, int fmt);
uint64_t mach_absolute_time(void);  // ns
double host_audio_ahead(int id);  // seconds queued and not yet played
void host_audio_run(int id, int on);
void host_audio_volume(int id, float v);
void host_audio_close(int id);
int host_mic_open(int device, double rate, int channels, int echoCancel);  // -> host stream id
void host_mic_run(int id, int on);
int host_mic_avail(int id);  // frames recorded and not yet read
void host_mic_read(int id, void *p, int frames, int bits);
void host_mic_close(int id);
int host_cap_count(int kind);  // 1 cameras, 2 microphones

typedef struct {
  double rate;
  uint32_t fmtId, flags, bytesPerPacket, framesPerPacket, bytesPerFrame, channels, bits, reserved;
} ASBD;

typedef struct AQBuf {
  uint32_t cap;
  void *data;
  uint32_t size;
  void *user;
  uint32_t pdCap;
  void *pd;
  uint32_t pdCount;
  double end;
} AQBuf;

typedef void (*AQCallback)(void *user, void *q, AQBuf *b);
typedef void (*AQInputCallback)(void *user, void *q, AQBuf *b, const void *start, uint32_t npackets,
                                const void *pd);
#define FW_AQ_MAX 32

typedef struct AQ {
  ASBD f;
  AQCallback cb;
  void *user;
  int host, running, fmt;
  // enqueued, not yet heard; the first `sent` are with the host
  AQBuf *queued[FW_AQ_MAX];
  int nq, sent;
  double total;  // seconds given to the host so far
  AQBuf *all[FW_AQ_MAX];
  int nall;
  float volume;
  struct AQ *next;
  // an input queue: its callback, and the frames recorded so far
  AQInputCallback in;
  double frames;
} AQ;

static AQ *queues;

enum { kAudioFormatLinearPCM = 0x6C70636D, kFlagFloat = 1, kFlagSigned = 4 };

enum {
  kAudioQueueParam_Volume = 1,
  kAudioQueueProperty_IsRunning = 0x6171726E,
  kAudioQueueProperty_StreamDescription = 0x61716674,
  kAudioConverterCurrentInputDescription = 0x61717464
};

static int fmtOf(const ASBD *f) {
  if (f->fmtId != kAudioFormatLinearPCM) {
    return -1;
  }
  if (f->flags & kFlagFloat) {
    return f->bits == 32 ? 1 : -1;
  }
  return f->bits == 16 ? 0 : f->bits == 32 ? 2 : f->bits == 8 ? 3 : -1;
}

int AudioQueueNewOutput(const ASBD *f, AQCallback cb, void *user, void *runLoop, void *mode, uint32_t flags,
                        AQ **out) {
  (void)runLoop;
  (void)mode;
  (void)flags;
  int fmt = fmtOf(f);
  // kAudioFormatUnsupportedDataFormatError 'fmt?'
  if (fmt < 0 || !f->channels || !f->bytesPerFrame) {
    return 0x666D743F;
  }
  AQ *q = calloc(1, sizeof *q);
  q->f = *f;
  q->cb = cb;
  q->user = user;
  q->fmt = fmt;
  q->volume = 1;
  q->host = host_audio_open(f->rate, (int)f->channels);
  q->next = queues;
  queues = q;
  *out = q;
  return 0;
}

// user is AIR's CTMicrophoneProvider {vtable, Microphone*}; Microphone {.. device index 384 .. use echo
// suppression 420}
int AudioQueueNewInput(const ASBD *f, AQInputCallback cb, void *user, void *runLoop, void *mode,
                       uint32_t flags, AQ **out) {
  (void)runLoop;
  (void)mode;
  (void)flags;
  if (f->fmtId != kAudioFormatLinearPCM || !f->channels || !f->bytesPerFrame) {
    return 0x666D743F;
  }
  const char *mic = ((const char **)user)[1];
  AQ *q = calloc(1, sizeof *q);
  q->f = *f;
  q->in = cb;
  q->user = user;
  q->volume = 1;
  q->host = host_mic_open(*(const int *)(mic + 384), f->rate, (int)f->channels, mic[420]);
  q->next = queues;
  queues = q;
  *out = q;
  return 0;
}

int AudioQueueAllocateBuffer(AQ *q, uint32_t cap, AQBuf **out) {
  if (q->nall >= FW_AQ_MAX) {
    return -50;
  }
  AQBuf *b = calloc(1, sizeof *b);
  b->cap = cap;
  b->data = calloc(1, cap ? cap : 1);
  q->all[q->nall++] = b;
  *out = b;
  return 0;
}

int AudioQueueAllocateBufferWithPacketDescriptions(AQ *q, uint32_t cap, uint32_t n, AQBuf **out) {
  (void)n;
  return AudioQueueAllocateBuffer(q, cap, out);
}

int AudioQueueFreeBuffer(AQ *q, AQBuf *b) {
  for (int i = 0; i < q->nall; i++) {
    if (q->all[i] == b) {
      q->all[i] = q->all[--q->nall];
      break;
    }
  }
  for (int i = 0; i < q->nq; i++) {
    if (q->queued[i] == b) {
      memmove(q->queued + i, q->queued + i + 1, (size_t)(--q->nq - i) * sizeof *q->queued);
      if (i < q->sent) {
        q->sent--;
      }
      break;
    }
  }
  free(b->data);
  free(b);
  return 0;
}

static void feed(AQ *q) {
  while (q->running && q->sent < q->nq) {
    AQBuf *b = q->queued[q->sent++];
    int frames = (int)(b->size / q->f.bytesPerFrame);
    if (frames > 0) {
      host_audio_write(q->host, b->data, frames, q->fmt);
    }
    q->total += frames / q->f.rate;
    b->end = q->total;
  }
}

int AudioQueueEnqueueBuffer(AQ *q, AQBuf *b, uint32_t npd, const void *pd) {
  (void)npd;
  (void)pd;
  if (q->nq >= FW_AQ_MAX) {
    return -50;
  }
  q->queued[q->nq++] = b;
  if (!q->in) {
    feed(q);
  }
  return 0;
}

int AudioQueueEnqueueBufferWithParameters(AQ *q, AQBuf *b, uint32_t npd, const void *pd, uint32_t trimStart,
                                          uint32_t trimEnd, uint32_t nparams, const void *params,
                                          const void *start, void *actualStart) {
  (void)trimStart;
  (void)trimEnd;
  (void)nparams;
  (void)params;
  (void)start;
  int e = AudioQueueEnqueueBuffer(q, b, npd, pd);
  // AudioTimeStamp: {sample time, host time, ..., flags at 56}. The player takes the start for the moment the
  // position after this buffer is reached, so it gets the end (on the phone, with its small buffers, the
  // difference is 23 ms)
  if (actualStart) {
    memset(actualStart, 0, 64);
    if (b->end && !e) {
      ((uint64_t *)actualStart)[1] = mach_absolute_time() + (uint64_t)(host_audio_ahead(q->host) * 1e9);
      ((uint32_t *)actualStart)[14] = 2;
    }
  }
  return e;
}

int AudioQueueStart(AQ *q, const void *when) {
  (void)when;
  q->running = 1;
  if (q->in) {
    host_mic_run(q->host, 1);
  } else {
    host_audio_run(q->host, 1);
    feed(q);
  }
  return 0;
}

int AudioQueuePrime(AQ *q, uint32_t n, uint32_t *prepared) {
  (void)q;
  (void)n;
  if (prepared) {
    *prepared = 0;
  }
  return 0;
}

int AudioQueuePause(AQ *q) {
  q->running = 0;
  (q->in ? host_mic_run : host_audio_run)(q->host, 0);
  return 0;
}

int AudioQueueStop(AQ *q, uint8_t immediate) {
  (void)immediate;
  q->running = 0;
  (q->in ? host_mic_run : host_audio_run)(q->host, 0);
  q->nq = q->sent = 0;
  return 0;
}

int AudioQueueFlush(AQ *q) {
  (void)q;
  return 0;
}

int AudioQueueReset(AQ *q) {
  q->nq = q->sent = 0;
  return 0;
}

int AudioQueueDispose(AQ *q, uint8_t immediate) {
  (void)immediate;
  for (AQ **p = &queues; *p; p = &(*p)->next) {
    if (*p == q) {
      *p = q->next;
      break;
    }
  }
  (q->in ? host_mic_close : host_audio_close)(q->host);
  for (int i = 0; i < q->nall; i++) {
    free(q->all[i]->data);
    free(q->all[i]);
  }
  free(q);
  return 0;
}

int AudioQueueGetParameter(AQ *q, uint32_t id, float *v) {
  *v = id == kAudioQueueParam_Volume ? q->volume : 0;
  return 0;
}

int AudioQueueSetParameter(AQ *q, uint32_t id, float v) {
  if (id == kAudioQueueParam_Volume) {
    q->volume = v;
    host_audio_volume(q->host, v);
  }
  return 0;
}

int AudioQueueGetProperty(AQ *q, uint32_t id, void *data, uint32_t *size) {
  if (id == kAudioQueueProperty_IsRunning && *size >= 4) {
    *(uint32_t *)data = (uint32_t)q->running;
    *size = 4;
    return 0;
  }
  if ((id == kAudioQueueProperty_StreamDescription || id == kAudioConverterCurrentInputDescription) &&
      *size >= sizeof(ASBD)) {
    memcpy(data, &q->f, sizeof(ASBD));
    *size = sizeof(ASBD);
    return 0;
  }
  return 0x77686174;  // kAudioQueueErr_InvalidProperty-ish ('what')
}

int AudioQueueGetPropertySize(AQ *q, uint32_t id, uint32_t *size) {
  (void)q;
  *size = id == kAudioQueueProperty_StreamDescription ? sizeof(ASBD) : 4;
  return 0;
}

// hand the buffers that have been heard back for refilling
void reflashed_threads_ahead(void);  // platform/system/threads.c
void reflashed_capture_poll(void);  // platform/media/capture.c

static void record(AQ *q) {
  while (q->running && q->nq) {
    AQBuf *b = q->queued[0];
    int frames = (int)(b->cap / q->f.bytesPerFrame);
    if (!frames || host_mic_avail(q->host) < frames) {
      return;
    }
    memmove(q->queued, q->queued + 1, (size_t)(--q->nq) * sizeof *q->queued);
    host_mic_read(q->host, b->data, frames, (int)q->f.bits);
    b->size = (uint32_t)frames * q->f.bytesPerFrame;
    uint64_t t[8] = {0};
    *(double *)t = q->frames;
    t[1] = mach_absolute_time();
    ((uint32_t *)t)[14] = 3;
    q->frames += frames;
    q->in(q->user, q, b, t, (uint32_t)frames, NULL);
  }
}

void fw_audio_poll(void) {
  reflashed_capture_poll();
  for (AQ *q = queues, *next; q; q = next) {
    next = q->next;
    if (q->in) {
      record(q);
      continue;
    }
    int guard = FW_AQ_MAX;
    while (q->running && q->sent && guard-- > 0 &&
           q->queued[0]->end <= q->total - host_audio_ahead(q->host) + 1e-6) {
      AQBuf *b = q->queued[0];
      memmove(q->queued, q->queued + 1, (size_t)(--q->nq) * sizeof *q->queued);
      q->sent--;
      if (q->cb) {
        reflashed_threads_ahead();
        q->cb(q->user, q, b);
      }
    }
  }
}

// ---- Audio Session (the C API; one session, always active, the speaker route)
typedef void (*ASListener)(void *user, uint32_t id, uint32_t size, const void *data);

int AudioSessionInitialize(void *runLoop, void *mode, void *interruption, void *user) {
  (void)runLoop;
  (void)mode;
  (void)interruption;
  (void)user;
  return 0;
}

int AudioSessionAddPropertyListener(uint32_t id, ASListener l, void *user) {
  (void)id;
  (void)l;
  (void)user;
  return 0;
}

int AudioSessionRemovePropertyListenerWithUserData(uint32_t id, ASListener l, void *user) {
  (void)id;
  (void)l;
  (void)user;
  return 0;
}

int AudioSessionSetActive(uint8_t on) {
  (void)on;
  return 0;
}

int AudioSessionSetProperty(uint32_t id, uint32_t size, const void *data) {
  (void)id;
  (void)size;
  (void)data;
  return 0;
}

int AudioSessionGetProperty(uint32_t id, uint32_t *size, void *data) {
  switch (id) {
  // kAudioSessionProperty_CurrentHardwareSampleRate 'chsr'
  case 0x63687372:
    if (*size >= 8) {
      *(double *)data = 44100;
      *size = 8;
    }
    return 0;
  // CurrentHardwareOutputNumberChannels 'choc'
  case 0x63686F63:
    if (*size >= 4) {
      *(uint32_t *)data = 2;
      *size = 4;
    }
    return 0;
  default:
    if (*size >= 4) {
      *(uint32_t *)data = 0;
      *size = 4;
    }
    return 0;
  }
}

// ---- AVAudioSession: one shared session on the built-in speaker; categories and options are recorded
id const AVAudioSessionCategoryAmbient = @"AVAudioSessionCategoryAmbient",
         AVAudioSessionCategorySoloAmbient = @"AVAudioSessionCategorySoloAmbient",
         AVAudioSessionCategoryPlayback = @"AVAudioSessionCategoryPlayback",
         AVAudioSessionCategoryRecord = @"AVAudioSessionCategoryRecord",
         AVAudioSessionCategoryPlayAndRecord = @"AVAudioSessionCategoryPlayAndRecord",
         AVAudioSessionModeDefault = @"AVAudioSessionModeDefault",
         AVAudioSessionInterruptionNotification = @"AVAudioSessionInterruptionNotification",
         AVAudioSessionRouteChangeNotification = @"AVAudioSessionRouteChangeNotification",
         AVAudioSessionInterruptionTypeKey = @"AVAudioSessionInterruptionTypeKey",
         AVAudioSessionRouteChangeReasonKey = @"AVAudioSessionRouteChangeReasonKey",
         AVAudioSessionPortBuiltInSpeaker = @"Speaker", AVAudioSessionPortHeadphones = @"Headphones",
         AVAudioSessionPortBuiltInReceiver = @"Receiver";

@interface AVAudioSessionPortDescription : NSObject {
@public
  id _type;
}
- (id)portType;
- (id)portName;
@end
@implementation AVAudioSessionPortDescription

- (id)portType {
  return _type;
}

- (id)portName {
  return _type;
}

- (id)UID {
  return _type;
}

@end
@interface AVAudioSessionRouteDescription : NSObject {
@public
  id _outputs;
}
- (id)outputs;
- (id)inputs;
@end
@implementation AVAudioSessionRouteDescription

- (id)outputs {
  return _outputs;
}

// only counted
- (id)inputs {
  return host_cap_count(2) ? _outputs : [NSArray array];
}

@end
@interface AVAudioSession : NSObject {
  id _category, _mode;
  NSUInteger _options;
  id _route;
}
@end
@implementation AVAudioSession

+ (id)sharedInstance {
  static AVAudioSession *s;
  if (!s) {
    s = [[AVAudioSession alloc] init];
    s->_category = AVAudioSessionCategorySoloAmbient;
    s->_mode = AVAudioSessionModeDefault;
    AVAudioSessionPortDescription *p = [[AVAudioSessionPortDescription alloc] init];
    p->_type = AVAudioSessionPortBuiltInSpeaker;
    AVAudioSessionRouteDescription *r = [[AVAudioSessionRouteDescription alloc] init];
    r->_outputs = [[NSArray alloc] initWithObjects:p, nil];
    s->_route = r;
  }
  return s;
}

- (BOOL)setCategory:(id)c error:(id *)e {
  if (e) {
    *e = nil;
  }
  _category = [c retain];
  return YES;
}

- (BOOL)setCategory:(id)c withOptions:(NSUInteger)o error:(id *)e {
  _options = o;
  return [self setCategory:c error:e];
}

- (BOOL)setCategory:(id)c mode:(id)m options:(NSUInteger)o error:(id *)e {
  _mode = [m retain];
  return [self setCategory:c withOptions:o error:e];
}

- (id)category {
  return _category;
}

- (NSUInteger)categoryOptions {
  return _options;
}

- (BOOL)setMode:(id)m error:(id *)e {
  if (e) {
    *e = nil;
  }
  _mode = [m retain];
  return YES;
}

- (id)mode {
  return _mode;
}

- (BOOL)setActive:(BOOL)a error:(id *)e {
  (void)a;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (BOOL)setActive:(BOOL)a withOptions:(NSUInteger)o error:(id *)e {
  (void)o;
  return [self setActive:a error:e];
}

- (id)currentRoute {
  return _route;
}

- (BOOL)overrideOutputAudioPort:(NSUInteger)p error:(id *)e {
  (void)p;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (double)sampleRate {
  return 44100;
}

- (BOOL)setPreferredSampleRate:(double)r error:(id *)e {
  (void)r;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (BOOL)setPreferredIOBufferDuration:(double)d error:(id *)e {
  (void)d;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (double)IOBufferDuration {
  return 0.023;
}

- (NSInteger)outputNumberOfChannels {
  return 2;
}

- (float)outputVolume {
  return 1;
}

- (BOOL)isOtherAudioPlaying {
  return NO;
}

- (BOOL)otherAudioPlaying {
  return NO;
}

- (BOOL)isInputAvailable {
  return host_cap_count(2) != 0;
}

- (BOOL)inputAvailable {
  return host_cap_count(2) != 0;
}

// AVAudioSessionRecordPermissionGranted 'grnt'; muting is SettingsManager's (platform/media/capture.c)
- (NSUInteger)recordPermission {
  return 0x67726E74;
}

- (void)requestRecordPermission:(void (^)(BOOL))b {
  if (b) {
    b(YES);
  }
}

@end

// ---- AVCaptureDevice: the player's cameras are platform/media/capture.c's. The system's permission is always
// there: whether the site may use a device is SettingsManager::IsMuted's question, as in Flash Player
@interface AVCaptureDevice : NSObject
@end
@implementation AVCaptureDevice

+ (NSInteger)authorizationStatusForMediaType:(id)t {
  (void)t;
  return 3;
}

+ (void)requestAccessForMediaType:(id)t completionHandler:(void (^)(BOOL))b {
  (void)t;
  if (b) {
    b(YES);
  }
}

+ (id)devicesWithMediaType:(id)t {
  (void)t;
  return [NSArray array];
}

+ (id)devices {
  return [NSArray array];
}

+ (id)defaultDeviceWithMediaType:(id)t {
  (void)t;
  return nil;
}

@end

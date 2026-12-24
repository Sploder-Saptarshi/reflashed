// AAC for AIR's sound, decoded by FFmpeg (native/build/ffmpeg.sh): a CSoundDecomp, next to AIR's own for MP3
// (see h264.c). What it does with the decoded frames is what FP35's CAACDecomp does, with FFmpeg in
// CAADecoder's place.
#include <stdint.h>
#include <string.h>
#include "libavcodec/avcodec.h"
#include "libavutil/channel_layout.h"
#include "libavutil/mem.h"
#include "../air-names.h"

enum { ZEROED = 1 };

void *SystemNew(unsigned long size, int options);
void SystemDelete(void *memory);

typedef struct {
  int descriptor, f4;
  int count;  // of samples it gives
  uint8_t *data;
  int size;
  int delay;  // samples to leave out at the start
} CSound;

enum { OUTPUT_RATE = 44100, FULL_SCALE = 32768 };

enum { MAX_FRAMES = 16, MAX_DECODED = 0x60000 / sizeof(float), MAX_CHANNELS = 8 };

enum { HISTORY = 32 };  // stereo samples the resampling filter looks at

typedef struct {
  int rate, channels, count;
} Frame;

typedef struct {
  void **vtable;
  // Where the output is between the newest two samples, in units of the two rates
  double position __attribute__((packed, aligned(4)));
  int index;
  float history[HISTORY * 2];
  void *data;
  CSound *sound;
  float *filters;
  void *player;
  // ours
  AVCodecContext *decoder;
  AVPacket *packet;
  AVFrame *picture;
  uint8_t *config;
  int config_size;
  _Bool is_ready, is_first_frame;
  int delay, filters_rate;
  Frame frames[MAX_FRAMES];  // those in `decoded`
  int frame_count;
  float *decoded;  // one or two channels, interleaved
  int decoded_count;
} AacSound;

_Static_assert(offsetof(AacSound, history) == 16 && offsetof(AacSound, player) == 284, "CSoundDecomp");

extern void *CSoundDecomp_vtable[];
void *CSoundDecomp_destroyBase(void *sound);
int CSoundDecomp_GetResamplePhase(void *sound, int rate);
void CSoundDecomp_createFilter(void *sound, double to, double from, int phases);
void CSoundDecomp_filter(void *sound, const float *filter, float *left, float *right);

// ---- Decoding

static void copy_channels(float *to, const AVFrame *frame, int channels) {
  float **from = (float **)frame->extended_data;
  for (int i = 0; i < frame->nb_samples; i++) {
    for (int channel = 0; channel < channels; channel++) {
      *to++ = from[channel][i] * FULL_SCALE;
    }
  }
}

typedef struct {
  float gains[2][MAX_CHANNELS];
  float sum;  // of the left side's
} Mix;

// Flash's fold-down, measured on the projector: the channels count as centre, front pair, surrounds (4: one
// at the back), LFE (6 and 8) in the order they're coded, whatever layout the file declares; scaled so it
// can't clip
static Mix fold_down(int channels) {
  Mix mix = {0};
  for (int channel = 0; channel < channels; channel++) {
    _Bool is_centre = channel == 0, is_front = channel < 3, is_last = channel == channels - 1;
    _Bool is_low_frequency = is_last && (channels == 6 || channels == 8);
    float gain = is_centre ? .70710678f : is_front ? 1 : is_low_frequency ? .35355339f : .5f;
    _Bool is_on_both = is_centre || (is_last && channels % 2 == 0);
    _Bool is_left = channel % 2;
    mix.gains[0][channel] = is_on_both || is_left ? gain : 0;
    mix.gains[1][channel] = is_on_both || !is_left ? gain : 0;
    mix.sum += mix.gains[0][channel];
  }
  return mix;
}

static void mix_channels(float *to, const AVFrame *frame, int channels) {
  float **from = (float **)frame->extended_data;
  Mix mix = fold_down(channels);
  for (int i = 0; i < frame->nb_samples; i++) {
    for (int side = 0; side < 2; side++) {
      float sum = 0;
      for (int channel = 0; channel < channels; channel++) {
        sum += from[channel][i] * mix.gains[side][channel];
      }
      *to++ = sum / mix.sum * FULL_SCALE;
    }
  }
}

static void silence(AVFrame *frame, int channels) {
  for (int channel = 0; channel < channels; channel++) {
    memset(frame->extended_data[channel], 0, frame->nb_samples * sizeof(float));
  }
}

static void keep_frame(AacSound *sound, AVFrame *frame) {
  int channels = frame->ch_layout.nb_channels;
  int kept_channels = channels > 2 ? 2 : channels;
  int count = frame->nb_samples * kept_channels;
  if (sound->frame_count == MAX_FRAMES || channels <= 0 || sound->decoded_count + count > (int)MAX_DECODED) {
    return;
  }
  // Adobe's decoder has no half window yet
  if (sound->is_first_frame) {
    silence(frame, channels);
    sound->is_first_frame = 0;
  }
  float *to = sound->decoded + sound->decoded_count;
  if (channels > 2) {
    mix_channels(to, frame, channels < MAX_CHANNELS ? channels : MAX_CHANNELS);
  } else {
    copy_channels(to, frame, channels);
  }
  sound->decoded_count += count;
  sound->frames[sound->frame_count++] = (Frame){frame->sample_rate, kept_channels, frame->nb_samples};
}

static void make_filters(AacSound *sound, int rate) {
  if (rate == sound->filters_rate) {
    return;
  }
  sound->filters_rate = rate;
  int phases = CSoundDecomp_GetResamplePhase(sound, rate);
  if (phases > 0) {
    CSoundDecomp_createFilter(sound, OUTPUT_RATE, rate, phases);
  }
}

// How many samples wait now
static int decode(AacSound *sound, const uint8_t *data, int size) {
  if (size <= 0 || av_new_packet(sound->packet, size)) {
    return 0;
  }
  memcpy(sound->packet->data, data, size);
  int error = avcodec_send_packet(sound->decoder, sound->packet);
  av_packet_unref(sound->packet);
  while (error >= 0 && avcodec_receive_frame(sound->decoder, sound->picture) >= 0) {
    keep_frame(sound, sound->picture);
    av_frame_unref(sound->picture);
  }
  if (!sound->frame_count) {
    return 0;
  }
  make_filters(sound, sound->frames[0].rate);
  int count = 0;
  for (int i = 0; i < sound->frame_count; i++) {
    count += sound->frames[i].count;
  }
  return count;
}

// config: a 0, then the AudioSpecificConfig
static void open_decoder(AacSound *sound, const uint8_t *config, int size, int delay) {
  if (sound->is_ready && sound->config_size == size && !memcmp(config, sound->config, size)) {
    return;
  }
  sound->is_ready = 0;
  sound->filters_rate = 0;
  if (sound->filters) {
    SystemDelete(sound->filters);
    sound->filters = NULL;
  }
  av_freep(&sound->config);
  sound->config = av_memdup(config, size);
  sound->config_size = size;

  avcodec_free_context(&sound->decoder);
  sound->decoder = avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_AAC));
  sound->decoder->extradata = av_mallocz(size + AV_INPUT_BUFFER_PADDING_SIZE);
  sound->decoder->extradata_size = size - 1;
  memcpy(sound->decoder->extradata, config + 1, size - 1);
  AVDictionary *options = NULL;
  av_dict_set(&options, "channel_order", "coded", 0);
  int error = avcodec_open2(sound->decoder, sound->decoder->codec, &options);
  av_dict_free(&options);
  if (error < 0) {
    avcodec_free_context(&sound->decoder);
    return;
  }
  sound->delay = delay;
  sound->is_ready = sound->is_first_frame = 1;
}

enum { CONFIG = 0, RAW_FRAME = 1 };  // the first byte, as in an FLV file

static void setup(AacSound *sound, CSound *input, _Bool is_reset, _Bool b) {
  (void)b;
  if (is_reset) {
    sound->decoded_count = sound->frame_count = 0;
    memset(sound->history, 0, sizeof sound->history);
    sound->index = 0;
    sound->position = 0;
  }
  const uint8_t *data = input->data;
  if (!data) {
    return;
  }
  if (data[0] == CONFIG) {
    input->count = 1;
    open_decoder(sound, data, input->size, input->delay);
  } else if (data[0] == RAW_FRAME && !sound->is_ready) {
    input->count = 1;
  } else if (data[0] == RAW_FRAME) {
    int count = decode(sound, data + 1, input->size - 1);
    if (count) {
      int rate = sound->frames[sound->frame_count - 1].rate;
      input->count = (int)((long long)count * OUTPUT_RATE / rate);
    }
  }
}

// ---- Resampling to 44100 Hz

static int16_t to_16_bits(float value) {
  long rounded = __builtin_lrintf(value);
  return (int16_t)(rounded < INT16_MIN ? INT16_MIN : rounded > INT16_MAX ? INT16_MAX : rounded);
}

static void remember(AacSound *sound, float left, float right) {
  int i = (sound->index++ & (HISTORY - 1)) * 2;
  sound->history[i] = left;
  sound->history[i + 1] = right;
}

// phases: how many `position` counts for one filter
static void next_output(AacSound *sound, double phases, float *left, float *right) {
  if (phases != 0 && sound->filters) {
    long phase = __builtin_lrint((sound->position + OUTPUT_RATE) * phases);
    CSoundDecomp_filter(sound, sound->filters + HISTORY * phase, left, right);
    return;
  }
  int i = (sound->index & (HISTORY - 1)) * 2;
  *left = sound->history[i];
  *right = sound->history[i + 1];
}

static void drop_decoded(AacSound *sound, const float *end) {
  sound->decoded_count -= (int)(end - sound->decoded);
  if (sound->decoded_count < 0) {
    sound->decoded_count = 0;
  }
  memmove(sound->decoded, end, sound->decoded_count * sizeof *end);
}

// Up to `wanted` stereo samples; NULL: they are left out. Answers how many
static int take(AacSound *sound, int16_t *output, int wanted) {
  if (!sound->is_ready) {
    return 0;
  }
  Frame *frame = &sound->frames[0];
  const float *input = sound->decoded;
  double rate = frame->rate;
  double phases = 2.2675736961451248e-05 * CSoundDecomp_GetResamplePhase(sound, frame->rate);  // 1 / 44100
  int left_to_do = wanted;
  while (sound->frame_count > 0 && left_to_do > 0) {
    while (frame->count > 0 && left_to_do > 0) {
      while (frame->count > 0 && sound->position >= 0) {
        sound->position -= OUTPUT_RATE;
        remember(sound, input[0], input[frame->channels - 1]);
        input += frame->channels;
        frame->count--;
      }
      if (!(sound->position < 0)) {
        continue;
      }
      float left, right;
      next_output(sound, phases, &left, &right);
      if (output) {
        *output++ = to_16_bits(left);
        *output++ = to_16_bits(right);
      }
      left_to_do--;
      sound->position += rate;
    }
    if (!frame->count) {
      memmove(frame, frame + 1, --sound->frame_count * sizeof *frame);
    }
  }
  drop_decoded(sound, input);
  return wanted - left_to_do;
}

static int decompress(AacSound *sound, int16_t *output, int count, int *timestamp) {
  (void)timestamp;
  if (count < 0) {
    count = 0;
  }
  if (!output) {
    sound->delay += count;
    return count;
  }
  if (sound->delay) {
    sound->delay -= take(sound, NULL, sound->delay);
  }
  if (sound->delay > 0) {
    return 0;
  }
  int taken = take(sound, output, count);
  sound->delay = 0;
  return taken;
}

// ---- The class

static void *destroy(AacSound *sound) {
  avcodec_free_context(&sound->decoder);
  av_packet_free(&sound->packet);
  av_frame_free(&sound->picture);
  av_freep(&sound->config);
  av_freep(&sound->decoded);
  return CSoundDecomp_destroyBase(sound);
}

static void delete(AacSound *sound) {
  destroy(sound);
  SystemDelete(sound);
}

enum { SETUP = 0, DECOMPRESS = 2, DESTROY = 9, DELETE = 10, FUNCTIONS = 15 };

static void *vtable[FUNCTIONS];

static AacSound *new_sound(void) {
  if (!vtable[0]) {
    memcpy(vtable, CSoundDecomp_vtable + 2, sizeof vtable);
    vtable[SETUP] = setup;
    vtable[DECOMPRESS] = decompress;
    vtable[DESTROY] = destroy;
    vtable[DELETE] = delete;
    av_log_set_level(AV_LOG_QUIET);
  }
  AacSound *sound = SystemNew(sizeof *sound, ZEROED);
  sound->vtable = vtable;
  sound->packet = av_packet_alloc();
  sound->picture = av_frame_alloc();
  sound->decoded = av_mallocz(MAX_DECODED * sizeof(float) + AV_INPUT_BUFFER_PADDING_SIZE);
  return sound;
}

enum { AAC = 10, SPEEX = 11 };  // the format's upper four bits, as in an FLV file

void *air_orig_CreateCoreSoundDecompressor(int format);

void *CreateCoreSoundDecompressor(int format) {
  return format >> 4 == AAC ? new_sound() : air_orig_CreateCoreSoundDecompressor(format);
}

// DecompressorList: its CorePlayer, then one decoder per format. AAC shares Speex's place, since a stream has
// one or the other
enum { SPEEX_PLACE = 5 };

void *air_orig_DecompressorSelect(void **list, int format, _Bool create);

void *DecompressorList_Select(void **list, int format, _Bool create) {
  int codec = format >> 4;
  AacSound *sound = list[SPEEX_PLACE];
  if (sound && create) {
    _Bool is_aac = sound->vtable == vtable;
    if ((codec == AAC && !is_aac) || (codec == SPEEX && is_aac)) {
      ((void (*)(void *))sound->vtable[DELETE])(sound);
      list[SPEEX_PLACE] = sound = NULL;
    }
  }
  if (codec != AAC) {
    return air_orig_DecompressorSelect(list, format, create);
  }
  if (!sound && create) {
    list[SPEEX_PLACE] = sound = new_sound();
  }
  return sound;
}

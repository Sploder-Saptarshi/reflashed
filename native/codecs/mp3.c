// MP3 as desktop Flash Player decodes it. AIR for iOS has libmad (fixed point, and no last frame: it wants
// bytes of a next one); Flash Player 35 has a floating point decoder behind the same PlatformMp3Decoder
// class. This is that class over FFmpeg's mp3float (with codecs/ffmpeg.patch): the framing rules below are
// Flash Player's (CMpegBitStream::DoSync).
#include <stdint.h>
#include <string.h>
#include "libavcodec/avcodec.h"
#include "libavutil/channel_layout.h"
#include "libavutil/mem.h"
#include "../air-names.h"
#include "../platform/fields.h"

// What the last sync found
typedef enum {
  AT_FRAME,
  SEARCHING,  // no frame yet
  LOST,
  INCOMPLETE,  // the next one isn't whole
  AT_END,
} State;

// In place of AIR's object, which is larger
typedef struct {
  AVCodecContext *decoder;
  AVPacket *packet;
  AVFrame *picture;
  uint8_t *input;
  int size;
  State state;
  _Bool is_last_input;
  uint32_t stream;  // the bits of STREAM_BITS that its headers have
} Mp3;

enum { INPUT_SIZE = 8192, HEADER_SIZE = 4 };

#define STREAM_BITS 0xfffe0c00u  // sync, version, layer and rate stay the same throughout a stream

// ---- Frames

typedef struct {
  int size;  // bytes; 0: there was no header
  int samples, rate, channels;
} Frame;

static uint32_t header_at(const uint8_t *data) {
  return (uint32_t)data[0] << 24 | data[1] << 16 | data[2] << 8 | data[3];
}

static Frame parse_header(uint32_t header) {
  enum { MPEG_2_5, RESERVED, MPEG_2, MPEG_1 };

  static const uint16_t kilobits[2][15] = {
      {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
      {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
  };
  static const uint16_t rates[3] = {44100, 48000, 32000};

  int version = header >> 19 & 3, layer = header >> 17 & 3;
  int bit_rate = header >> 12 & 15, rate = header >> 10 & 3;
  _Bool has_padding = header >> 9 & 1, is_mono = (header >> 6 & 3) == 3;
  _Bool is_layer_3 = header >> 21 == 0x7ff && layer == 1;
  if (!is_layer_3 || version == RESERVED || bit_rate == 0 || bit_rate == 15 || rate == 3) {
    return (Frame){0};
  }
  Frame frame = {
      .samples = version == MPEG_1 ? 1152 : 576,
      .rate = rates[rate] >> (version == MPEG_1   ? 0
                              : version == MPEG_2 ? 1
                                                  : 2),
      .channels = is_mono ? 1 : 2,
  };
  frame.size = frame.samples / 8 * kilobits[version != MPEG_1][bit_rate] * 1000 / frame.rate + has_padding;
  return frame;
}

static void drop(Mp3 *mp3, int size) {
  mp3->size -= size;
  memmove(mp3->input, mp3->input + size, mp3->size);
}

static State next_frame(const Mp3 *mp3) {
  uint32_t header = header_at(mp3->input);
  Frame frame = parse_header(header);
  if ((header & STREAM_BITS) != mp3->stream || !frame.size) {
    return LOST;
  }
  if (mp3->size - HEADER_SIZE >= frame.size) {
    uint32_t next = header_at(mp3->input + frame.size);
    return (next & STREAM_BITS) == mp3->stream ? AT_FRAME : LOST;
  }
  return mp3->size >= frame.size ? AT_FRAME : INCOMPLETE;
}

// A stream starts with two headers a frame apart
static State first_frame(Mp3 *mp3) {
  State state = SEARCHING;
  int at = 0;
  for (; mp3->size - at >= HEADER_SIZE; at++) {
    uint32_t header = header_at(mp3->input + at);
    Frame frame = parse_header(header);
    if (!frame.size) {
      continue;
    }
    if (mp3->size - at - HEADER_SIZE < frame.size) {
      break;
    }
    if (((header ^ header_at(mp3->input + at + frame.size)) & STREAM_BITS) == 0) {
      mp3->stream = header & STREAM_BITS;
      state = AT_FRAME;
      break;
    }
  }
  drop(mp3, at);
  return state;
}

static State synchronize(Mp3 *mp3) {
  if (mp3->state == AT_END) {
    return AT_END;
  }
  _Bool is_in_stream = mp3->state == AT_FRAME || mp3->state == INCOMPLETE;
  if (mp3->size < HEADER_SIZE) {
    mp3->state = is_in_stream ? INCOMPLETE : SEARCHING;
  } else {
    mp3->state = is_in_stream ? next_frame(mp3) : first_frame(mp3);
  }
  if (mp3->is_last_input && (mp3->state == SEARCHING || mp3->state == INCOMPLETE)) {
    mp3->state = AT_END;
  }
  return mp3->state;
}

// ---- The class

void PlatformMp3Decoder_Init(Mp3 *mp3) {
  mp3->size = 0;
  mp3->is_last_input = 0;
  mp3->state = SEARCHING;
  mp3->stream = 0;
  if (mp3->decoder) {
    avcodec_flush_buffers(mp3->decoder);
  }
}

Mp3 *PlatformMp3Decoder_construct(Mp3 *mp3) {
  memset(mp3, 0, sizeof *mp3);
  mp3->decoder = avcodec_alloc_context3(avcodec_find_decoder_by_name("mp3float"));
  mp3->decoder->err_recognition = AV_EF_CRCCHECK | AV_EF_EXPLODE;
  mp3->decoder->thread_count = 1;
  if (avcodec_open2(mp3->decoder, mp3->decoder->codec, NULL) < 0) {
    avcodec_free_context(&mp3->decoder);
  }
  mp3->packet = av_packet_alloc();
  mp3->picture = av_frame_alloc();
  mp3->input = av_malloc(INPUT_SIZE);
  mp3->state = SEARCHING;
  return mp3;
}

Mp3 *PlatformMp3Decoder_destroy(Mp3 *mp3) {
  avcodec_free_context(&mp3->decoder);
  av_packet_free(&mp3->packet);
  av_frame_free(&mp3->picture);
  av_freep(&mp3->input);
  return mp3;
}

void PlatformMp3Decoder_Finish(Mp3 *mp3) {
  (void)mp3;
}

// How many bytes it took
int PlatformMp3Decoder_Refill(Mp3 *mp3, int size, const uint8_t *data) {
  int room = INPUT_SIZE - mp3->size;
  if (size > room) {
    size = room;
  }
  if (size <= 0) {
    return 0;
  }
  memcpy(mp3->input + mp3->size, data, size);
  mp3->size += size;
  return size;
}

// This one has a copy of the source
void PlatformMp3Decoder_SourceBufferReallocated(Mp3 *mp3, const uint8_t *before, int size, uint8_t *after) {
  (void)mp3;
  (void)before;
  (void)size;
  (void)after;
}

_Bool PlatformMp3Decoder_IsSrcBufferInUse(Mp3 *mp3, const uint8_t *data, unsigned size) {
  (void)mp3;
  (void)data;
  (void)size;
  return 0;
}

static _Bool decode(Mp3 *mp3, const Frame *frame, int16_t *output) {
  if (av_new_packet(mp3->packet, frame->size)) {
    return 0;
  }
  memcpy(mp3->packet->data, mp3->input, frame->size);
  AVFrame *decoded = mp3->picture;
  _Bool is_whole = avcodec_send_packet(mp3->decoder, mp3->packet) >= 0 &&
                   avcodec_receive_frame(mp3->decoder, decoded) >= 0 &&
                   decoded->nb_samples == frame->samples && decoded->ch_layout.nb_channels == frame->channels;
  av_packet_unref(mp3->packet);
  if (is_whole) {
    float **channels = (float **)decoded->extended_data;
    for (int i = 0; i < frame->samples; i++) {
      for (int channel = 0; channel < frame->channels; channel++) {
        *output++ = (int16_t)(channels[channel][i] * 32768.f);  // whole numbers already
      }
    }
  }
  av_frame_unref(decoded);
  return is_whole;
}

// What Decode answers
typedef enum { DECODED, NEEDS_DATA, LOST_STREAM, BROKEN, ENDED } Result;

Result PlatformMp3Decoder_Decode(Mp3 *mp3, int16_t *output, int room, int *written, int *rate,
                                 int *channels) {
  *written = 0;
  switch (synchronize(mp3)) {
  case SEARCHING:
  case INCOMPLETE: return NEEDS_DATA;
  case LOST:
    mp3->is_last_input = 1;
    if (mp3->decoder) {
      avcodec_flush_buffers(mp3->decoder);
    }
    return LOST_STREAM;
  case AT_END: mp3->is_last_input = 1; return ENDED;
  case AT_FRAME: break;
  }

  Frame frame = parse_header(header_at(mp3->input));
  int size = frame.samples * frame.channels * (int)sizeof *output;
  if (room < size || !mp3->decoder) {
    return BROKEN;
  }
  if (!decode(mp3, &frame, output)) {
    memset(output, 0, size);
  }
  drop(mp3, frame.size);
  *written = size;
  *rate = frame.rate;
  *channels = frame.channels;
  return DECODED;
}

// CMp3Decomp
#define SOURCE_POSITION 296
#define SOURCE 328

// CMp3Decomp::GetDecompressedData's call to Decode comes through here (native/retarget/ir-patches.txt): Flash
// Player tops the decoder up before each frame, so that it sees the next header; AIR did so only when the
// decoder ran dry
Result reflashed_mp3_decode(Mp3 *mp3, int16_t *output, int room, int *written, int *rate, int *channels,
                            void *sound, int source_size) {
  int *position = &FIELD(sound, SOURCE_POSITION, int);
  const uint8_t *source = FIELD(sound, SOURCE, const uint8_t *);
  *position += PlatformMp3Decoder_Refill(mp3, source_size - *position, source + *position);
  return PlatformMp3Decoder_Decode(mp3, output, room, written, rate, channels);
}

// Video.smoothing as on the desktop: AVM1 (callbacks, ir-patches.txt) and AVM2. AIR for iOS never lets a
// video be smoothed, only unsmoothed.
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"
#include "../fields.h"

#define VIDEO_OBJECT 44  // VideoObject: its SObject
// SObject
#define OBJECT_CHARACTER 28
#define OBJECT_EDGES 88
#define OBJECT_AUXILIARY 148  // bit 0 is a flag
#define AUXILIARY_BITMAP 8
#define CHARACTER_FLAGS 13

enum { SMOOTHED = 1 };

// SBitmapCore
#define BITMAP_FORMAT 32
#define BITMAP_WIDTH 40
#define BITMAP_HEIGHT 48
#define BITMAP_DECODER 240

enum { RGB = 5, YUV = 6 };

#define DECODER_TEXTURE 24  // VideoDecompressor

enum { STYLE_NOT_SMOOTHED = 2 };

_Bool SBitmapCore_PICreate(void *bitmap, int format, int width, int height, void *colors, _Bool, _Bool);
void SBitmapCore_LockBits(void *bitmap, _Bool);
void SBitmapCore_UnlockBits(void *bitmap);
void *SBitmapCore_GetBMBaseAddr(void *bitmap);
_Bool VideoDecompressor_CreateBGRA(void *decoder, void *bitmap);

static uint8_t *character_flags(void *object) {
  return &FIELD(FIELD(object, OBJECT_CHARACTER, void *), CHARACTER_FLAGS, uint8_t);
}

// The bitmap of a video that is drawn straight from the decoder, which can't be smoothed
static void *decoders_bitmap(void *object) {
  void *auxiliary = (void *)(FIELD(object, OBJECT_AUXILIARY, uintptr_t) & ~1u);
  void *bitmap = auxiliary ? FIELD(auxiliary, AUXILIARY_BITMAP, void *) : NULL;
  void *decoder = bitmap ? FIELD(bitmap, BITMAP_DECODER, void *) : NULL;
  _Bool is_direct = decoder && !FIELD(decoder, DECODER_TEXTURE, void *) &&
                    FIELD(bitmap, BITMAP_FORMAT, int) == YUV;
  return is_direct ? bitmap : NULL;
}

static void convert_to_rgb(void *bitmap, _Bool is_drawn) {
  SBitmapCore_PICreate(bitmap, RGB, FIELD(bitmap, BITMAP_WIDTH, int), FIELD(bitmap, BITMAP_HEIGHT, int), NULL,
                       0, 0);
  SBitmapCore_LockBits(bitmap, 1);
  void *pixels = SBitmapCore_GetBMBaseAddr(bitmap);
  if (pixels) {
    FIELD(pixels, 0, uint64_t) = 0;
  }
  VideoDecompressor_CreateBGRA(FIELD(bitmap, BITMAP_DECODER, void *), bitmap);
  if (!is_drawn) {
    SBitmapCore_UnlockBits(bitmap);
  }
}

void reflashed_video_smooth(void *object, _Bool on) {
  void *bitmap = on ? decoders_bitmap(object) : NULL;
  if (bitmap) {
    convert_to_rgb(bitmap, FIELD(object, OBJECT_EDGES, void *) != NULL);
  }
  uint8_t *flags = character_flags(object);
  *flags = (*flags & ~SMOOTHED) | (on ? SMOOTHED : 0);
}

void VideoObject_set_smoothing(void *video, _Bool on) {
  void *object = FIELD(video, VIDEO_OBJECT, void *);
  if (object) {
    reflashed_video_smooth(object, on);
  }
}

// SObject::BuildEdges: the bitmap style of a video. AIR for iOS always sets "not smoothed"
int16_t reflashed_video_style(void *object, int16_t style) {
  return *character_flags(object) & SMOOTHED ? style : style | STYLE_NOT_SMOOTHED;
}

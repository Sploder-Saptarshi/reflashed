/* Video.smoothing as on the desktop: AVM1 (callbacks, ir-patches.txt) and AVM2. AIR for iOS never lets a
 * video be smoothed, only unsmoothed. */
#include <stdint.h>
#include "../../air-names.h"
#define AT(p, off, type) (*(type *)((char *)(p) + (off)))
_Bool SBitmapCore_PICreate(void *b, int type, int w, int h, void *colors, _Bool, _Bool);
void SBitmapCore_LockBits(void *b, _Bool);
void SBitmapCore_UnlockBits(void *b);
void *SBitmapCore_GetBMBaseAddr(void *b);
_Bool VideoDecompressor_CreateBGRA(void *v, void *b);

/* VideoObject {SObject 44}, SObject {character 28, edges 88, auxiliary data 148 with a flag in bit 0 {bits
 * 8}}, SBitmapCore {format 32, width 40, height 48, decoder 240}, VideoDecompressor {texture 24} */
void reflashed_video_smooth(void *o, _Bool on) {
  void *aux = (void *)(AT(o, 148, uintptr_t) & ~1u), *b = aux ? AT(aux, 8, void *) : 0,
       *v = b ? AT(b, 240, void *) : 0;
  if (on && v && !AT(v, 24, void *) && AT(b, 32, int) == 6) {
    /* drawn straight from the decoder so far, which can't be smoothed: RGB from now on */
    SBitmapCore_PICreate(b, 5, AT(b, 40, int), AT(b, 48, int), 0, 0, 0);
    SBitmapCore_LockBits(b, 1);
    void *p = SBitmapCore_GetBMBaseAddr(b);
    if (p) {
      AT(p, 0, uint64_t) = 0;
    }
    VideoDecompressor_CreateBGRA(v, b);
    if (!AT(o, 88, void *)) {
      SBitmapCore_UnlockBits(b);
    }
  }
  uint8_t *f = &AT(AT(o, 28, void *), 13, uint8_t);
  *f = (*f & ~1) | on;
}

void VideoObject_set_smoothing(void *t, _Bool on) {
  if (AT(t, 44, void *)) {
    reflashed_video_smooth(AT(t, 44, void *), on);
  }
}

/* SObject::BuildEdges: the bitmap style of a video; 2 is "not smoothed", which AIR for iOS always sets */
int16_t reflashed_video_style(void *o, int16_t style) {
  return AT(AT(o, 28, void *), 13, uint8_t) & 1 ? style : style | 2;
}

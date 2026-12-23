/* Video.smoothing as on the desktop: AVM1 (callbacks, irpatch.txt) and AVM2. AIR for iOS never lets a video
 * be smoothed, only unsmoothed. */
#include <stdint.h>
#define AT(p, off, type) (*(type *)((char *)(p) + (off)))
_Bool _ZN11SBitmapCore8PICreateE11EBitmapTypeiiP11SColorTablebb(void *b, int type, int w, int h, void *colors,
                                                                _Bool, _Bool);
void _ZN11SBitmapCore8LockBitsEb(void *b, _Bool);
void _ZN11SBitmapCore10UnlockBitsEv(void *b);
void *_ZN11SBitmapCore13GetBMBaseAddrEv(void *b);
_Bool _ZN17VideoDecompressor10CreateBGRAEP11SBitmapCore(void *v, void *b);

/* VideoObject {SObject 44}, SObject {character 28, edges 88, auxiliary data 148 with a flag in bit 0 {bits
 * 8}}, SBitmapCore {format 32, width 40, height 48, decoder 240}, VideoDecompressor {texture 24} */
void air_video_smooth(void *o, _Bool on) {
  void *aux = (void *)(AT(o, 148, uintptr_t) & ~1u), *b = aux ? AT(aux, 8, void *) : 0,
       *v = b ? AT(b, 240, void *) : 0;
  if (on && v && !AT(v, 24, void *) && AT(b, 32, int) == 6) {
    /* drawn straight from the decoder so far, which can't be smoothed: RGB from now on */
    _ZN11SBitmapCore8PICreateE11EBitmapTypeiiP11SColorTablebb(b, 5, AT(b, 40, int), AT(b, 48, int), 0, 0, 0);
    _ZN11SBitmapCore8LockBitsEb(b, 1);
    void *p = _ZN11SBitmapCore13GetBMBaseAddrEv(b);
    if (p) {
      AT(p, 0, uint64_t) = 0;
    }
    _ZN17VideoDecompressor10CreateBGRAEP11SBitmapCore(v, b);
    if (!AT(o, 88, void *)) {
      _ZN11SBitmapCore10UnlockBitsEv(b);
    }
  }
  uint8_t *f = &AT(AT(o, 28, void *), 13, uint8_t);
  *f = (*f & ~1) | on;
}

void _ZN7avmplus11VideoObject13set_smoothingEb(void *t, _Bool on) {
  if (AT(t, 44, void *)) {
    air_video_smooth(AT(t, 44, void *), on);
  }
}

/* SObject::BuildEdges: the bitmap style of a video; 2 is "not smoothed", which AIR for iOS always sets */
int16_t air_video_style(void *o, int16_t style) {
  return AT(AT(o, 28, void *), 13, uint8_t) & 1 ? style : style | 2;
}

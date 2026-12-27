// C versions of the few AIR codec routines whose armv7 version is assembly and that the arm64 slice cannot
// supply.

#include "../../air_names.h"

// Each 16-bit half of v clipped to 0..255 (used by the VP6/Spark intra IDCT before taking the low bytes).
int ClipPackedShorts(int v) {
  int lo = (short)(v & 0xffff), hi = (short)((unsigned)v >> 16);
  lo = lo < 0 ? 0 : lo > 255 ? 255 : lo;
  hi = hi < 0 ? 0 : hi > 255 ? 255 : hi;
  return (hi << 16) | lo;
}

// Copy12x12_ARM9E: the 12x12 pixels around a VP6 block, for the loop filter at old block edges
// (VP6_PredictFilteredBlock). armv7 keeps them 12 bytes apart; the arm64 slice's C version writes rows 16
// bytes apart, so it must not be used here.
void Copy12x12_C(const unsigned char *s, unsigned char *d, unsigned stride) {
  for (int y = 0; y < 12; y++, s += stride, d += 12) {
    __builtin_memcpy(d, s, 12);
  }
}

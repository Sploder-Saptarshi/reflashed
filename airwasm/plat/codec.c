// C versions of the few AIR codec routines that exist only as ARM assembly in both slices of the SDK.

// Each 16-bit half of v clipped to 0..255 (used by the VP6/Spark intra IDCT before taking the low bytes).
int ClipPackedShorts(int v) {
  int lo = (short)(v & 0xffff), hi = (short)((unsigned)v >> 16);
  lo = lo < 0 ? 0 : lo > 255 ? 255 : lo;
  hi = hi < 0 ? 0 : hi > 255 ? 255 : hi;
  return (hi << 16) | lo;
}

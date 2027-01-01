// Device text in Flash Player on Windows and Linux: every glyph's advance is a whole number of pixels. AIR
// for iOS keeps fractions, and rounds only where it takes a character for a space
// (CTEDevice::DeviceModeTextDrawOrMeasure: it rounds the advance then). Its question is answered here, for
// every character.

_Bool reflashed_rounds_advance(void *device, unsigned short character) {
  (void)device;
  (void)character;
  return 1;
}

// Bitmaps that AIR makes for a moment (coreplayer::View::CreateCanvas), empty. AIR does not clear them, and
// then reads what it did not write: a filter blends the picture into one, and BitmapData.copyPixels of a
// bitmap onto itself copies through one that also has what lies outside of the bitmap. Where memory had been
// used before, parts of older pictures then showed, another time others. New memory of the system is 0, so
// that Flash mostly shows none.
#include "../../air-names.h"
#include "canvas.h"

void FillRect(Canvas *canvas, const SRect *area, int color);
Canvas *View_CreateCanvas(void *view, int width, int height, int format, int flags);

Canvas *reflashed_empty_canvas(void *view, int width, int height, int format, int flags) {
  Canvas *canvas = View_CreateCanvas(view, width, height, format, flags);
  // AIR also makes canvases of 2e9 x 2e9 (copyPixels with such a rectangle; the stress movie as2stress/c14),
  // whose number of bytes does not fit in an int: what memory they have is not that large
  if (canvas && height > 0 && width <= INT32_MAX / 4 / height) {
    FillRect(canvas, &(SRect){0, width, 0, height}, 0);
  }
  return canvas;
}

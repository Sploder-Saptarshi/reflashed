// Sound that goes on while the stage's picture is painted (sound_meanwhile.c)
#pragma once

#include "../threads/helpers.h"

void reflashed_sound_while_painting(void);

// After every sub-scanline. Helper threads leave it to the page's own, which paints a part of the picture too
static inline void sound_after_sub_scanline(void) {
  // Mostly microseconds, but 16 ms where hundreds of shapes lie over each other
  enum { SUB_SCANLINES = 64 };

  static unsigned count;
  if (!helper_index() && ++count % SUB_SCANLINES == 0) {
    reflashed_sound_while_painting();
  }
}

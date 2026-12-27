// On a device Core Audio's own thread has the mixer fill the next buffer, also while the main thread paints.
// Here both are on the page's thread, and sound is refilled between turns of its event loop: when a picture
// took longer than what was in the queue, there was a gap. So the queue is looked at during painting too.
//
// Only while the stage is painted: no script runs then, so none sees its sounds move on between two lines.
// BitmapData.draw paints in the middle of one.
#include "sound_meanwhile.h"
#include "../../air_names.h"

void fw_audio_rescue(void);  // apple/AudioToolbox/AudioQueue.m
void air_orig_UpdateRects(void *list, const void *rects, unsigned count);

static _Bool paints_stage;

void reflashed_sound_while_painting(void) {
  if (paints_stage) {
    fw_audio_rescue();
  }
}

void DisplayList_UpdateRects(void *list, const void *rects, unsigned count) {
  paints_stage = 1;
  // the script before it may have taken long
  fw_audio_rescue();
  air_orig_UpdateRects(list, rects, count);
  paints_stage = 0;
}

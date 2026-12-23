// The video decode thread of AIR's AsyncAVDecoder: when it goes on.
//
// It decodes one picture ahead. While that one waits to be shown it sleeps, for up to a second, until a shown
// picture is released (ReleaseVideoFrame). But the first picture stays on the screen until the second is
// there, so nothing was released, and a stream without B-frames stood still for its first second. Here the
// thread also wakes when the picture is taken.
#include "../air-names.h"

enum { DECODE_THREAD_WAIT = 612 };  // AsyncAVDecoder's TThreadWait

void TThreadWait_Kick(void *wait);
_Bool air_orig_AVGetVideoFrame(void *decoder, int time, void *frame, _Bool any);

_Bool AsyncAVDecoder_GetVideoFrame(void *decoder, int time, void *frame, _Bool any) {
  _Bool taken = air_orig_AVGetVideoFrame(decoder, time, frame, any);
  if (taken) {
    TThreadWait_Kick((char *)decoder + DECODE_THREAD_WAIT);
  }
  return taken;
}

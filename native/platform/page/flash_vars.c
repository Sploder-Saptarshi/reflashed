// FlashVars: AIR's stage view gives the root movie an empty FlashVars string (CTPlayer::NsSetFlashVars("")).
// native/retarget/ir-patches.txt renames CTPlayer::GetFlashVarsString, which ScriptPlayer::PushDataBuf
// asks for the root movie's FlashVars, so the page's FlashVars (src/player/host/page/system.ts
// host_flashvars) are used when it has any.
#include "../../air-names.h"

const char *air_orig_GetFlashVarsString(const void *player);
int host_flashvars(char *buf, int n);
void reflashed_page_params(void *player);  // navigation.c

const char *CTPlayer_GetFlashVarsString(const void *player) {
  static char buf[65536];
  static int n = -1;
  if (n < 0) {
    n = host_flashvars(buf, sizeof buf);
    reflashed_page_params((void *)player);
  }
  return n > 0 ? buf : air_orig_GetFlashVarsString(player);
}

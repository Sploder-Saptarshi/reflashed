// FlashVars: AIR's stage view gives the root movie an empty FlashVars string (CTPlayer::NsSetFlashVars("")).
// native/retarget/ir-patches.txt renames CTPlayer::GetFlashVarsString, which ScriptPlayer::PushDataBuf
// asks for the root movie's FlashVars, so the page's FlashVars (src/player/host/page/system.ts
// host_flashvars) are used when it has any.
#include "../../air-names.h"

const char *air_orig_GetFlashVarsString(const void *player);
int host_flashvars(char *text, int size);
void reflashed_page_params(void *player);  // page_parameters.c

const char *CTPlayer_GetFlashVarsString(const void *player) {
  static char text[65536];
  static int length = -1;
  if (length < 0) {
    length = host_flashvars(text, sizeof text);
    reflashed_page_params((void *)player);
  }
  return length > 0 ? text : air_orig_GetFlashVarsString(player);
}

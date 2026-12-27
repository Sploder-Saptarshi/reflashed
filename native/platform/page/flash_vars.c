// FlashVars: AIR's stage view gives the root movie an empty FlashVars string (CTPlayer::NsSetFlashVars("")).
// native/retarget/ir-patches.txt renames CTPlayer::GetFlashVarsString, which ScriptPlayer::PushDataBuf
// asks for the root movie's FlashVars, so the page's FlashVars (src/player/host/page/system.ts
// host_flashvars) are used when it has any.
#include <stddef.h>
#include "../../air-names.h"

void *malloc(size_t);
const char *air_orig_GetFlashVarsString(const void *player);
int host_flashvars(char *text, int size);
void reflashed_page_params(void *player);  // page_parameters.c

const char *CTPlayer_GetFlashVarsString(const void *player) {
  // as long as they are: nothing of Adobe's cuts them (CTPlayer::NsSetFlashVars copies and DecodeQueryString
  // takes strings of any length)
  static char *text;
  static int length = -1;
  if (length < 0) {
    length = host_flashvars(NULL, 0);
    text = malloc(length + 1);
    host_flashvars(text, length + 1);
    reflashed_page_params((void *)player);
  }
  return length > 0 ? text : air_orig_GetFlashVarsString(player);
}

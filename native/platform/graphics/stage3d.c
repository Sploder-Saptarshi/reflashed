/* CTPlayer::CreateContext3DRenderStage: AIR for iOS makes a context for the render modes 0 (auto), 2 and 4; a
 * movie that asks for "software" got Error #3702. There is one renderer here, so every mode gets it. */
#include "../../air_names.h"

void *air_orig_CreateContext3DRenderStage(void *player, void *view, int mode, int profile, _Bool *pending,
                                          int n);
void reflashed_stage3d_multi(void *view, int n);  // platform/graphics/stage3d_list.c

void *CTPlayer_CreateContext3DRenderStage(void *player, void *view, int mode, int profile, _Bool *pending,
                                          int n) {
  reflashed_stage3d_multi(view, n);
  return air_orig_CreateContext3DRenderStage(player, view, mode == 2 || mode == 4 ? mode : 0, profile,
                                             pending, n);
}

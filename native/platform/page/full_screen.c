/* Full screen (Stage.displayState) and fscommand.
 *
 * AIR for iOS keeps Flash Player's rules (#2152 without the page's allowFullScreen or a user's action, the
 * fullScreen events, fullScreenSourceRect) and takes "the status bar is hidden" for full screen;
 * apple/UIKit/UIApplication.m passes that on to the page (host_fullscreen). ActionScript 2 goes through
 * CTPlayer::SetFullScreen, empty on iOS. native/retarget/weak-symbols.txt lets these in. fscommand(name,
 * args) becomes a request for "FSCommand:name" with the arguments as its window (navigation.c), which iOS
 * drops; Flash Player in a page calls the page's <id>_DoFSCommand(name, args), the projector carries out a
 * few commands itself.
 */
#include "../../air-names.h"

int strncasecmp(const char *, const char *, __SIZE_TYPE__);
void View_SetFullScreen(void *view, _Bool on, _Bool interactive);
_Bool View_IsFullScreenInteractive(const void *view);
void View_DispatchFullScreenInteractiveAcceptedEvent(void *view);
_Bool CTPlayer_PlatformFSCommand(void *player, const char *cmd, const char *args, _Bool fromScript);
void host_fscommand(const char *name, const char *args, int projector);
extern int reflashed_projector; /* page_parameters.c */

void CTPlayer_SetFullScreen(void *player, _Bool on, void *view) {
  (void)player;
  if (view) {
    View_SetFullScreen(view, on, 0);
  }
}

/* the page left full screen, or refused it (cmd 15, arg 0); the visitor allowed the keyboard (arg 2) */
void reflashed_fullscreen(void *view, int arg) {
  if (arg == 2) {
    if (View_IsFullScreenInteractive(view)) {
      View_DispatchFullScreenInteractiveAcceptedEvent(view);
    }
  } else {
    View_SetFullScreen(view, arg, 0);
  }
}

/* a request for "FSCommand:name": 1 when it was one */
_Bool reflashed_fscommand(void *player, const char *url, const char *args) {
  if (strncasecmp(url, "FSCommand:", 10)) {
    return 0;
  }
  if (reflashed_projector) {
    CTPlayer_PlatformFSCommand(player, url, args ? args : "", 1);
  }
  host_fscommand(url + 10, args ? args : "", reflashed_projector);
  return 1;
}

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
#include "../../air_names.h"
#include "player_view.h"

int strncasecmp(const char *, const char *, __SIZE_TYPE__);
void View_SetFullScreen(void *view, _Bool on, _Bool interactive);
_Bool View_IsFullScreenInteractive(const void *view);
void View_DispatchFullScreenInteractiveAcceptedEvent(void *view);
_Bool CTPlayer_PlatformFSCommand(void *player, const char *cmd, const char *args, _Bool fromScript);
void host_fscommand(const char *name, const char *args, int projector);
extern int reflashed_projector; /* page_parameters.c */
extern float fw_screen_size[3]; /* apple/UIKit: points, and the pixels in each */
_Bool View_GetFullScreen(const void *view);
void air_orig_SetFullScreenRect(void *player, int left, int right, int top, int bottom);

#define MAX_SOURCE 2880 /* CorePlayer's limit on each side */

static struct {
  int width, height; /* of fullScreenSourceRect; 0: none */
} source;

void CorePlayer_SetFullScreenRect(void *player, int left, int right, int top, int bottom) {
  source.width = right - left < MAX_SOURCE ? right - left : MAX_SOURCE;
  source.height = bottom - top < MAX_SOURCE ? bottom - top : MAX_SOURCE;
  air_orig_SetFullScreenRect(player, left, right, top, bottom);
}

/* In full screen a source rect is scaled up to fill the screen, centred. Flash Player draws it at its own
 * size and has the display scale that, so the View gets the mouse in the rect's pixels and adds its corner.
 * AIR draws it scaled, and the View has to be given the same */
void reflashed_source_pixels(const void *view, int *x, int *y) {
  if (source.width <= 0 || source.height <= 0 || !View_GetFullScreen(view)) {
    return;
  }
  float width = fw_screen_size[0] * fw_screen_size[2], height = fw_screen_size[1] * fw_screen_size[2];
  float across = width / source.width, down = height / source.height;
  float scale = across < down ? across : down;
  *x = (int)__builtin_floorf((*x - (width - source.width * scale) / 2) / scale);
  *y = (int)__builtin_floorf((*y - (height - source.height * scale) / 2) / scale);
}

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

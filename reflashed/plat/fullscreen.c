/* Full screen (Stage.displayState) and fscommand.
 *
 * AIR for iOS keeps Flash Player's rules (#2152 without the page's allowFullScreen or a user's action, the
 * fullScreen events, fullScreenSourceRect) and takes "the status bar is hidden" for full screen;
 * objc/fw/UIKit.m passes that on to the page (host_fullscreen). ActionScript 2 goes through
 * CTPlayer::SetFullScreen, empty on iOS. tools/air/weaken.txt lets these in. fscommand(name, args) becomes a
 * request for "FSCommand:name" with the arguments as its window (navigate.c), which iOS drops; Flash Player
 * in a page calls the page's <id>_DoFSCommand(name, args), the projector carries out a few commands itself.
 */
int strncasecmp(const char *, const char *, __SIZE_TYPE__);
void _ZN10coreplayer4View13SetFullScreenEbb(void *view, _Bool on, _Bool interactive);
_Bool _ZNK10coreplayer4View23IsFullScreenInteractiveEv(const void *view);
void _ZN10coreplayer4View42DispatchFullScreenInteractiveAcceptedEventEv(void *view);
_Bool _ZN8CTPlayer17PlatformFSCommandEPKcS1_b(void *cp, const char *cmd, const char *args, _Bool fromScript);
void host_fscommand(const char *name, const char *args, int projector);
extern int air_projector;

void _ZN8CTPlayer13SetFullScreenEbPN10coreplayer4ViewE(void *cp, _Bool on, void *view) {
  (void)cp;
  if (view) {
    _ZN10coreplayer4View13SetFullScreenEbb(view, on, 0);
  }
}

/* the page left full screen, or refused it (cmd 15, arg 0); the visitor allowed the keyboard (arg 2) */
void air_fullscreen(void *view, int arg) {
  if (arg == 2) {
    if (_ZNK10coreplayer4View23IsFullScreenInteractiveEv(view)) {
      _ZN10coreplayer4View42DispatchFullScreenInteractiveAcceptedEventEv(view);
    }
  } else {
    _ZN10coreplayer4View13SetFullScreenEbb(view, arg, 0);
  }
}

/* a request for "FSCommand:name": 1 when it was one */
int air_fscommand(void *cp, const char *url, const char *args) {
  if (strncasecmp(url, "FSCommand:", 10)) {
    return 0;
  }
  if (air_projector) {
    _ZN8CTPlayer17PlatformFSCommandEPKcS1_b(cp, url, args ? args : "", 1);
  }
  host_fscommand(url + 10, args ? args : "", air_projector);
  return 1;
}

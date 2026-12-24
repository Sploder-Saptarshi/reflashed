// The keyboard's state and the focus.
//
// Key.isDown and Key.isToggled (AS2), and whether the player has the focus: Flash Player asks the platform
// (CTPlayer::IsKeyDown, IsKeyToggled, HaveHostFocus), and AIR for iOS answers no, no and always, since a
// touch device has no keyboard state to read and an app is alone on its screen. Here the page keeps the state
// of each key code from the DOM's events (src/player/host/page/input.ts keyState: Flash key codes are the
// browser's keyCode values, 32 the space bar, 65 'A', 37-40 the arrows, and 1, 2 and 4 the mouse buttons),
// and tells when the player gets or loses the focus. As on the desktop player a key is not down while the
// focus is elsewhere.
//
// weak-symbols.txt makes AIR's copies weak.
#include <stddef.h>
#include "../../air-names.h"
#include "../fields.h"

#define RUNTIME_PLAYER 52  // AIRRuntime
// CorePlayer
#define PLAYER_DISPLAY_LIST 364  // of the main window
#define PLAYER_FOCUSED_WINDOW 956
#define WINDOW_VIEW 28
#define VIEW_DISPLAY_LIST 36
#define DISPLAY_LIST_VIEW 668
#define DISPLAY_LIST_FOCUS 828  // GCWeakRef to an object on the stage

int host_key_down(int code);
int host_key_toggled(int code);
void *runtime_AIRRuntime_getRuntime(void);
void CTPlayer_Activate(void *player, _Bool on);
void *GCWeakRef_get(void *reference);
void *View_GetWindow(void *view);

static _Bool focused = 1;

_Bool CTPlayer_IsKeyDown(void *player, int code, _Bool flag) {
  (void)player;
  (void)flag;
  return focused && host_key_down(code) != 0;
}

_Bool CTPlayer_IsKeyToggled(void *player, int code, _Bool flag) {
  (void)player;
  (void)flag;
  return focused && host_key_toggled(code) != 0;
}

_Bool CTPlayer_HaveHostFocusImpl(void *player) {
  (void)player;
  return focused;
}

// Exported: the player got or lost the focus (the activate and deactivate events; the movie's text field or
// button loses it too)
void reflashed_focus(int on) {
  void *runtime = runtime_AIRRuntime_getRuntime();
  void *player = runtime ? FIELD(runtime, RUNTIME_PLAYER, void *) : NULL;
  focused = on != 0;
  if (player) {
    CTPlayer_Activate(player, focused);
  }
}

// The object with the focus. Flash Player has one window, which has it from the start; AIR's gets it after
// the first frames, so a text field's caret and Selection said nothing in them: until then, the main
// window's.

void *CorePlayer_GetFocusedDisplayList(void *player) {
  void *window = FIELD(player, PLAYER_FOCUSED_WINDOW, void *);
  void *view = window ? FIELD(window, WINDOW_VIEW, void *) : NULL;
  return view ? FIELD(view, VIEW_DISPLAY_LIST, void *) : FIELD(player, PLAYER_DISPLAY_LIST, void *);
}

void *CorePlayer_GetFocusedView(void *player) {
  void *window = FIELD(player, PLAYER_FOCUSED_WINDOW, void *);
  if (window) {
    return FIELD(window, WINDOW_VIEW, void *);
  }
  void *display_list = FIELD(player, PLAYER_DISPLAY_LIST, void *);
  return display_list ? FIELD(display_list, DISPLAY_LIST_VIEW, void *) : NULL;
}

void *CorePlayer_GetFocusedWindow(void *player) {
  void *window = FIELD(player, PLAYER_FOCUSED_WINDOW, void *);
  void *view = window ? NULL : CorePlayer_GetFocusedView(player);
  return view ? View_GetWindow(view) : window;
}

void *CorePlayer_GetFocusedSObject(void *player) {
  void *display_list = CorePlayer_GetFocusedDisplayList(player);
  void *reference = display_list ? FIELD(display_list, DISPLAY_LIST_FOCUS, void *) : NULL;
  return reference ? GCWeakRef_get(reference) : NULL;
}

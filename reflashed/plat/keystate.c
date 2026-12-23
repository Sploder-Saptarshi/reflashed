/* Key.isDown and Key.isToggled (AS2), and whether the player has the focus: Flash Player asks the platform
   (CTPlayer::IsKeyDown, IsKeyToggled, HaveHostFocus), and AIR for iOS answers no, no and always, since a
   touch device has no keyboard state to read and an app is alone on its screen. Here the page keeps the state
   of each key code from the DOM's events (src/player/host/input.ts keyState: Flash key codes are the
   browser's keyCode values, 32 the space bar, 65 'A', 37-40 the arrows, and 1, 2 and 4 the mouse buttons),
   and tells when the player gets or loses the focus (air_focus: the activate and deactivate events, and the
   focus leaves the movie's text field or button). As on the desktop player a key is not down while the focus
   is elsewhere. weaken.txt makes AIR's copies weak. */
int host_key_down(int code);
int host_key_toggled(int code);
static _Bool focused = 1;

_Bool _ZN8CTPlayer9IsKeyDownEib(void *player, int code, _Bool b) {
  (void)player;
  (void)b;
  return focused && host_key_down(code) != 0;
}

_Bool _ZN8CTPlayer12IsKeyToggledEib(void *player, int code, _Bool b) {
  (void)player;
  (void)b;
  return focused && host_key_toggled(code) != 0;
}

_Bool _ZN8CTPlayer17HaveHostFocusImplEv(void *player) {
  (void)player;
  return focused;
}

void *_ZN7runtime10AIRRuntime10getRuntimeEv(void);
void _ZN8CTPlayer8ActivateEb(void *player, _Bool on);

/* exported: the player got (1) or lost (0) the focus */
void air_focus(int on) {
  char *rt = _ZN7runtime10AIRRuntime10getRuntimeEv();
  void *player = rt ? *(void **)(rt + 52) : 0;
  focused = on != 0;
  if (player) {
    _ZN8CTPlayer8ActivateEb(player, focused);
  }
}

/* The object with the focus: Flash Player has one window, which has it from the start; AIR's gets it after
   the first frames, so a text field's caret and Selection said nothing in them. CorePlayer: +364 the main
   DisplayList, +956 the focused window; Window +28 the view, View +36 its DisplayList, DisplayList +668 the
   view, +828 a GCWeakRef to the object. */
void *_ZN4MMgc9GCWeakRef3getEv(void *ref);
#define AT(p, off) (*(char **)((char *)(p) + (off)))
void *_ZN10coreplayer4View9GetWindowEv(void *);

void *_ZN10CorePlayer21GetFocusedDisplayListEv(void *cp) {
  char *w = AT(cp, 956), *v = w ? AT(w, 28) : 0;
  return v ? AT(v, 36) : AT(cp, 364);
}

void *_ZN10CorePlayer14GetFocusedViewEv(void *cp) {
  char *w = AT(cp, 956), *d = AT(cp, 364);
  return w ? AT(w, 28) : d ? AT(d, 668) : 0;
}

void *_ZN10CorePlayer16GetFocusedWindowEv(void *cp) {
  void *w = AT(cp, 956), *v = w ? 0 : _ZN10CorePlayer14GetFocusedViewEv(cp);
  return v ? _ZN10coreplayer4View9GetWindowEv(v) : w;
}

void *_ZN10CorePlayer17GetFocusedSObjectEv(void *cp) {
  char *d = _ZN10CorePlayer21GetFocusedDisplayListEv(cp), *r = d ? AT(d, 828) : 0;
  return r ? _ZN4MMgc9GCWeakRef3getEv(r) : 0;
}

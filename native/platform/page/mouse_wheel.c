/* The mouse wheel. AIR for iOS has no View::MouseWheel, so this does Flash Player's part.
   MouseEvent.MOUSE_WHEEL goes to the object under the mouse (the stage's root when there is none) with the
   delta in lines (3 a notch on Windows), and a TextField there with mouseWheelEnabled scrolls by it. */
#include "player_view.h"

int PlayerAvmCore_constant(void *core, int c);
_Bool air_orig_DispatchMouseEvent(void *o, void *type, _Bool b, _Bool c, double x, double y, void *rel, int d,
                                  int e, _Bool *f, _Bool g);
int DisplayList_HitButton(void *dl, int *pt, _Bool b);
void *SObject_GetDisplayObject(void *so);
void RichEdit_SetVScrollIndex(void *re, int line);
void SObject_Modify(void *so, int how, _Bool *b);
/* TextField.mouseWheelEnabled: AIR for iOS's accessors are stubs (false, nothing kept); here it is true
   unless a movie turned it off for that field (a short list of such fields) */
static void *wheel_off[64];
static int wheel_off_n;

_Bool TextFieldObject_get_mouseWheelEnabled(void *t) {
  for (int i = 0; i < 64; i++) {
    if (wheel_off[i] == t) {
      return 0;
    }
  }
  return 1;
}

void TextFieldObject_set_mouseWheelEnabled(void *t, _Bool on) {
  for (int i = 0; i < 64; i++) {
    if (wheel_off[i] == t) {
      if (on) {
        wheel_off[i] = 0;
      }
      return;
    }
  }
  if (!on) {
    wheel_off[wheel_off_n++ % 64] = t;
  }
}

/* The same for an AS2 text field, whose property AIR lists without code behind it (NativeTextField's natives
   57 and 58): a free bit in the field's RichEdit. */
#define RE_WHEEL_OFF 0x40000000

typedef struct {
  void *core;
  uint32_t thread;
  int argc;
  int *argv;
  _Bool isNew;
  int ret, self, id;
} NativeInfo;

void *CorePlayer_ToObject(void *cp, const int *atom);
_Bool CorePlayer_ToBoolean(void *cp, const int *atom);
void ScriptAtom_SetBoolean(int *a, _Bool b);
void air_orig_NativeTextField(NativeInfo *ni);

void NativeTextField_DispatchProc(NativeInfo *ni) {
  if (ni->id != 57 && ni->id != 58) {
    air_orig_NativeTextField(ni);
    return;
  }
  void *o = CorePlayer_ToObject(ni->core, &ni->self);
  char *th = o && *((unsigned char *)o + 81) == 2
                 ? (*(void *(***)(void *))o)[4](o)
                 : NULL; /* 81: the object's type, 2 a text field; its clip */
  char *re = th ? reflashed_rich_edit(*(void **)(th + 56)) : NULL;
  if (!re) {
    return;
  }
  if (ni->id == 57) {
    ScriptAtom_SetBoolean(&ni->ret, !(TEXT_FLAGS(re) & RE_WHEEL_OFF));
  } else if (ni->argc > 0) {
    _Bool on = CorePlayer_ToBoolean(ni->core, ni->argv);
    TEXT_FLAGS(re) = (TEXT_FLAGS(re) & ~RE_WHEEL_OFF) | (on ? 0 : RE_WHEEL_OFF);
  }
}

#define DL_ROOT 328 /* DisplayList: the root SObject (armv7 layout) */
#define K_MOUSE_WHEEL 53
void *ScriptAtom_construct(int *a);
void *ScriptAtom_destroy(int *a);
void ScriptAtom_SetNumber(int *a, double d, void *cp);
_Bool CorePlayer_InvokeListenerScripts(void *cp, const char *obj, const char *fn, int *args, int n, _Bool a,
                                       _Bool b, void *dl);
char *DisplayList_HitTest(void *dl, int *pt);
void ScriptAtom_SetMovieClip(int *a, void *thread);
void *SObject_GetOwnerThread(void *so);

void reflashed_wheel(void *v, int x, int y, int delta) {
  void *dl = VIEW_DISPLAY_LIST(v), *cp = VIEW_PLAYER(v);
  if (!dl || !cp || !delta) {
    return;
  }
  int pt[2] = {x, y};
  void *volatile so = (void *)(uintptr_t)DisplayList_HitButton(
      dl, pt, 0); /* volatile: on the stack, where the collector sees it while the movie's handler runs */
  if (!so) {
    so = *(void **)((char *)dl + DL_ROOT);
  }
  void *d = so ? SObject_GetDisplayObject(so) : NULL;
  _Bool cancelled = 0;
  if (d) {
    air_orig_DispatchMouseEvent(
        d, (void *)(uintptr_t)PlayerAvmCore_constant(*(void **)((char *)cp + 60), K_MOUSE_WHEEL), 1, 0, x, y,
        NULL, delta, 0, &cancelled, 0);
  }
  void *ch = so ? OBJECT_CHARACTER(so) : NULL;
  char *re = reflashed_rich_edit(so);
  if (ch && re && CHARACTER_TYPE(ch) == EDIT_TEXT && (!d || TextFieldObject_get_mouseWheelEnabled(d)) &&
      !(TEXT_FLAGS(re) & RE_WHEEL_OFF)) { /* an edit text; AS2's have no display object */
    int line = TEXT_FIRST_LINE(re) - delta;
    RichEdit_SetVScrollIndex(re, line < 0 ? 0 : line);
    SObject_Modify(so, 1, NULL); /* TextField.scrollV = */
  }
  /* ActionScript 2: Mouse listeners' onMouseWheel(delta, the clip under the mouse), after the text has
   * scrolled (View::MouseWheel) */
  int args[2];
  ScriptAtom_construct(&args[0]);
  ScriptAtom_construct(&args[1]);
  ScriptAtom_SetNumber(&args[0], delta, cp);
  int at[2] = {x, y};
  char *top = DisplayList_HitTest(dl, at);
  void *volatile thread = top ? SObject_GetOwnerThread(top) : NULL;
  if (thread) {
    ScriptAtom_SetMovieClip(&args[1], thread);
  }
  CorePlayer_InvokeListenerScripts(cp, "Mouse", "onMouseWheel", args, 2, 0, 1, dl);
  ScriptAtom_destroy(&args[1]);
  ScriptAtom_destroy(&args[0]);
}

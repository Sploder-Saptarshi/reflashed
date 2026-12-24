/* Runs our code inside the player, with the stage's View at hand (player_view.h) */
#include "page.h"
#include "player_view.h"

/* native/retarget/keyboard_events.py: with mode 4 it calls reflashed_entered_cb in place of sending a key */
void reflashed_key_event(void *player, void *arg, int mode);
void *runtime_AIRRuntime_getRuntime(void);
void *GCWeakRef_get(void *ref);
void DisplayList_Invalidate(void *dl);

#define AUXILIARY_RICH_EDIT 24  // SObjectAuxiliaryData

static void (*entered_fn)(void *view, void *arg);

_Bool reflashed_entered_cb(void *view, void *arg, void *unused) {
  (void)unused;
  if (entered_fn) {
    entered_fn(view, arg);
  }
  return 0;
}

int reflashed_enter(void (*fn)(void *view, void *arg), void *arg) {
  char *runtime = runtime_AIRRuntime_getRuntime();
  void *player = runtime ? FIELD(runtime, RUNTIME_PLAYER, void *) : NULL; /* its CTPlayer, a CorePlayer */
  if (!player) {
    return 0;
  }
  void (*before)(void *, void *) = entered_fn;
  entered_fn = fn;
  reflashed_key_event(player, arg, 4);
  entered_fn = before;
  return 1;
}

struct with_player {
  void (*fn)(void *player, void *arg);
  void *arg;
};

static void call_with_player(void *view, void *arg) {
  struct with_player *call = arg;
  if (view) {
    call->fn(FIELD(view, VIEW_PLAYER, void *), call->arg);
  }
}

int reflashed_enter_with(void (*fn)(void *player, void *arg), void *arg) {
  struct with_player call = {fn, arg};
  return reflashed_enter(call_with_player, &call);
}

void *reflashed_focused_object(void *display_list) {
  void *ref = display_list ? FIELD(display_list, DISPLAY_LIST_FOCUS, void *) : NULL;
  return ref ? GCWeakRef_get(ref) : NULL;
}

char *reflashed_rich_edit(void *object) {
  char *auxiliary = object ? (char *)(FIELD(object, SOBJECT_AUXILIARY, uintptr_t) & ~(uintptr_t)1) : NULL;
  return auxiliary ? FIELD(auxiliary, AUXILIARY_RICH_EDIT, char *) : NULL;
}

char *reflashed_selectable_text(void *object) {
  char *character = object ? FIELD(object, SOBJECT_CHARACTER, char *) : NULL;
  if (!character || FIELD(character, CHARACTER_TYPE, int) != EDIT_TEXT) {
    return NULL;
  }
  char *text = reflashed_rich_edit(object);
  return text && !(FIELD(text, TEXT_FLAGS, int) & NOT_SELECTABLE) ? text : NULL;
}

static void invalidate(void *view, void *arg) {
  (void)arg;
  void *display_list = view ? FIELD(view, VIEW_DISPLAY_LIST, void *) : NULL;
  if (display_list) {
    reflashed_look_set_density(FIELD(view, VIEW_PLAYER, void *));  // the page's zoom, or another screen
    DisplayList_Invalidate(display_list);
  }
}

/* After the player's element changed size (apple/UIKit/UIApplication.m fw_resize): redraws the whole stage,
   as Flash Player does, so that a still movie shows at the new size without waiting for something to change
 */
int reflashed_invalidate(void) {
  return reflashed_enter(invalidate, NULL);
}

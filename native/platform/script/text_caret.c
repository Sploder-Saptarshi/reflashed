// The caret of text fields blinks, as on the desktop. AIR for iOS leaves that to UITextField: its CTPlayer's
// BlinkCursor does nothing, nothing keeps the caret lit while the user types or clicks, and a field that
// loses the focus is not drawn again, so its caret stayed. native/retarget/ir-patches.txt sends the two
// functions of RichEdit here; text_keys.c reports keys.
#include <stddef.h>
#include "../page/player_view.h"
#include "text_fields.h"

// Flash Player 35 lets 35 ticks of a 60th of a second pass between two states
enum { BLINK_MS = 600 };

double host_now(void);
int fw_timer_add(double at, void (*fn)(void *), void *context);
void fw_timer_cancel(int id);
int SObject_GetDisplay(void *object);
void CorePlayer_BlinkCursor(void *player);
void DisplayList_SetCursorBlink(void *display_list, _Bool on);
void SObject_Modify(void *object, int kind, _Bool *changed);
void air_orig_RichEditOnFocus(void *edit, _Bool focused);
_Bool air_orig_RichEditMouseDown(void *edit, const void *event);

static void *focused_field;
static int timer;

static void restart(void);

static void toggle(void *player, void *unused) {
  (void)unused;
  CorePlayer_BlinkCursor(player);
}

static void blink(void *unused) {
  (void)unused;
  timer = 0;
  if (reflashed_enter_with(toggle, NULL) && focused_field) {
    restart();
  }
}

static void restart(void) {
  if (timer) {
    fw_timer_cancel(timer);
  }
  timer = fw_timer_add(host_now() + BLINK_MS, blink, NULL);
}

// Lights the caret for a whole period again
void reflashed_caret_show(void *edit) {
  void *object = FIELD(edit, EDIT_OBJECT, void *);
  void *display_list = object ? (void *)(uintptr_t)SObject_GetDisplay(object) : NULL;
  if (display_list && edit == focused_field) {
    DisplayList_SetCursorBlink(display_list, 1);
    restart();
  }
}

void RichEdit_OnFocus(void *edit, _Bool focused) {
  air_orig_RichEditOnFocus(edit, focused);
  if (focused) {
    focused_field = edit;
    restart();
  } else if (focused_field == edit) {
    focused_field = NULL;
  }
  // as Flash Player's does: the caret comes or goes now
  void *object = FIELD(edit, EDIT_OBJECT, void *);
  if (object) {
    SObject_Modify(object, 1, NULL);
  }
}

_Bool RichEdit_handleMouseDown(void *edit, const void *event) {
  reflashed_caret_show(edit);
  return air_orig_RichEditMouseDown(edit, event);
}

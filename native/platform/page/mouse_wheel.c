// The mouse wheel. AIR for iOS has no View::MouseWheel, so this does Flash Player's part.
// MouseEvent.MOUSE_WHEEL goes to the object under the mouse (the stage's root when there is none) with the
// delta in lines (3 a notch on Windows), a TextField there with mouseWheelEnabled scrolls by it, and then
// ActionScript 2's Mouse listeners are called.
#include "player_view.h"
#include "../script/event_names.h"
#include "../script/native_info.h"

int DisplayList_HitButton(void *display_list, int *point, _Bool b);
void *DisplayList_HitTest(void *display_list, int *point);
void *SObject_GetDisplayObject(void *object);
void *SObject_GetOwnerThread(void *object);
void SObject_Modify(void *object, int how, _Bool *b);
void RichEdit_SetVScrollIndex(void *rich_edit, int line);
_Bool air_orig_DispatchMouseEvent(void *target, void *type, _Bool bubbles, _Bool cancelable, double x,
                                  double y, void *related, int delta, int clicks, _Bool *cancelled, _Bool g);
_Bool CorePlayer_InvokeListenerScripts(void *player, const char *object, const char *function,
                                       ScriptAtom *arguments, int count, _Bool a, _Bool b,
                                       void *display_list);

// ---- TextField.mouseWheelEnabled

// AIR for iOS's accessors are stubs (false, nothing kept); here it is true unless a movie turned it off for
// that field

enum { MAX_FIELDS_OFF = 64 };

static void *fields_off[MAX_FIELDS_OFF];

static void **find_field_off(const void *field) {
  for (void **entry = fields_off; entry < fields_off + MAX_FIELDS_OFF; entry++) {
    if (*entry == field) {
      return entry;
    }
  }
  return NULL;
}

_Bool TextFieldObject_get_mouseWheelEnabled(void *field) {
  return !find_field_off(field);
}

void TextFieldObject_set_mouseWheelEnabled(void *field, _Bool on) {
  static unsigned next;
  void **entry = find_field_off(field);
  if (entry && on) {
    *entry = NULL;
  } else if (!entry && !on) {
    fields_off[next++ % MAX_FIELDS_OFF] = field;
  }
}

// The same for an AS2 text field, whose property AIR lists without code behind it (two of NativeTextField's
// natives): a free bit in the field's RichEdit
enum { WHEEL_OFF = 0x40000000 };  // TEXT_FLAGS

enum { GET_MOUSE_WHEEL_ENABLED = 57, SET_MOUSE_WHEEL_ENABLED = 58 };

#define GET_THREAD 4  // a text field's virtual function: its clip's ScriptThread

typedef void *(*VirtualFunction)(void *object);

void air_orig_NativeTextField(NativeInfo *call);

static char *as2_rich_edit(void *object) {
  if (!object || FIELD(object, OBJECT_TYPE, uint8_t) != TEXT_FIELD_TYPE) {
    return NULL;
  }
  void *thread = FIELD(object, 0, VirtualFunction *)[GET_THREAD](object);
  return thread ? reflashed_rich_edit(FIELD(thread, THREAD_SOBJECT, void *)) : NULL;
}

void NativeTextField_DispatchProc(NativeInfo *call) {
  if (call->id != GET_MOUSE_WHEEL_ENABLED && call->id != SET_MOUSE_WHEEL_ENABLED) {
    air_orig_NativeTextField(call);
    return;
  }
  char *text = as2_rich_edit(CorePlayer_ToObject(call->player, &call->self));
  if (!text) {
    return;
  }
  int *flags = &FIELD(text, TEXT_FLAGS, int);
  if (call->id == GET_MOUSE_WHEEL_ENABLED) {
    ScriptAtom_SetBoolean(&call->result, !(*flags & WHEEL_OFF));
  } else if (call->argument_count > 0) {
    _Bool on = CorePlayer_ToBoolean(call->player, call->arguments);
    *flags = (*flags & ~WHEEL_OFF) | (on ? 0 : WHEEL_OFF);
  }
}

// ---- A turn of the wheel

static void scroll_text(void *object, void *display_object, int delta) {
  void *character = FIELD(object, SOBJECT_CHARACTER, void *);
  char *text = reflashed_rich_edit(object);
  if (!character || !text || FIELD(character, CHARACTER_TYPE, int) != EDIT_TEXT) {
    return;
  }
  _Bool is_off = (display_object && !TextFieldObject_get_mouseWheelEnabled(display_object)) ||
                 (FIELD(text, TEXT_FLAGS, int) & WHEEL_OFF);  // AS2's have no display object
  if (!is_off) {
    int line = FIELD(text, TEXT_FIRST_LINE, int) - delta;
    RichEdit_SetVScrollIndex(text, line < 0 ? 0 : line);
    SObject_Modify(object, 1, NULL);  // as TextField.scrollV's setter does
  }
}

// ActionScript 2: onMouseWheel(delta, the clip under the mouse)
static void call_listeners(void *player, void *display_list, int x, int y, int delta) {
  ScriptAtom arguments[2];
  ScriptAtom_construct(&arguments[0]);
  ScriptAtom_construct(&arguments[1]);
  ScriptAtom_SetNumber(&arguments[0], delta, player);
  int point[2] = {x, y};
  void *top = DisplayList_HitTest(display_list, point);
  void *volatile thread = top ? SObject_GetOwnerThread(top) : NULL;
  if (thread) {
    ScriptAtom_SetMovieClip(&arguments[1], thread);
  }
  CorePlayer_InvokeListenerScripts(player, "Mouse", "onMouseWheel", arguments, 2, 0, 1, display_list);
  ScriptAtom_destroy(&arguments[1]);
  ScriptAtom_destroy(&arguments[0]);
}

void reflashed_wheel(void *view, int x, int y, int delta) {
  void *display_list = FIELD(view, VIEW_DISPLAY_LIST, void *), *player = FIELD(view, VIEW_PLAYER, void *);
  if (!display_list || !player || !delta) {
    return;
  }
  int point[2] = {x, y};
  // volatile: on the stack, where the collector sees it while the movie's handler runs
  void *volatile object = (void *)(uintptr_t)DisplayList_HitButton(display_list, point, 0);
  if (!object) {
    object = FIELD(display_list, DISPLAY_LIST_ROOT, void *);
  }
  void *display_object = object ? SObject_GetDisplayObject(object) : NULL;
  if (display_object) {
    _Bool cancelled = 0;
    air_orig_DispatchMouseEvent(display_object, event_name(player, MOUSE_WHEEL), 1, 0, x, y, NULL, delta, 0,
                                &cancelled, 0);
  }
  if (object) {
    scroll_text(object, display_object, delta);
  }
  call_listeners(player, display_list, x, y, delta);
}

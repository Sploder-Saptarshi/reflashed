/* Mouse input, through the desktop player's coreplayer::View entry points, which AIR keeps (its iOS touch
 * code calls them through CTPlayer::PostMouseEvent for the left button). x, y are view pixels (the canvas's
 * drawing buffer). */
#include "player_view.h"
#include "cursor.h"
#include "../script/event_names.h"

_Bool View_MouseMove(void *view, int x, int y, _Bool down, _Bool b);
_Bool View_MouseDown(void *view, int x, int y, int clicks);
_Bool View_MouseUp(void *view, int x, int y, int clicks);
_Bool View_RightMouseDown(void *view, int x, int y, int clicks);
_Bool View_RightMouseUp(void *view, int x, int y, int clicks);
_Bool View_MiddleMouseDown(void *view, int x, int y, int clicks);
_Bool View_MiddleMouseUp(void *view, int x, int y, int clicks);
void View_CancelCapture(void *view, _Bool leave);
int View_CalculateCursor(void *view);
void CorePlayer_DoPlay(void *player, _Bool a, _Bool b);

int DisplayList_HitButton(void *display_list, int *point, _Bool b);
void *SObject_GetDisplayObject(void *object);
_Bool EventDispatcherObject_HasAnyEventListeners(void *target, void *type, _Bool b);
_Bool air_orig_DispatchMouseEvent(void *target, void *type, _Bool bubbles, _Bool cancelable, double x,
                                  double y, void *related, int delta, int clicks, _Bool *cancelled, _Bool g);

void reflashed_wheel(void *view, int x, int y, int delta); /* mouse_wheel.c */
int reflashed_edit_items(void *rich_edit); /* platform/script/text_keys.c */
void reflashed_ctxmenu_open(void *player, char *display_list, int x, int y,
                            void *target); /* context_menu.c */

/* ---- the right button: which menu Flash Player would show for it */

static struct {
  void *context_menu, *right_down, *right_click; /* names of the events; context_menu: NULL but in a press */
  _Bool wanted; /* a menu is to be shown */
  _Bool taken; /* the movie gets a click instead */
  _Bool heard; /* the movie listens for rightMouseDown */
  void *target; /* what MouseEvent.CONTEXT_MENU went to; NULL: the movie cancelled the event */
  int edit_items; /* the press was on the text field with the focus: the items of its Edit menu */
} right_press;

_Bool EventDispatcherObject_DispatchMouseEvent(void *target, void *type, _Bool bubbles, _Bool cancelable,
                                               double x, double y, void *related, int delta, int clicks,
                                               _Bool *cancelled, _Bool g) {
  /* Flash Player's DispatchMouseEvent has one step AIR's lacks: a rightMouseDown whose path has a rightClick
     listener counts as handled, so the movie gets the click and the player shows no menu */
  if (right_press.context_menu && type == right_press.right_down) {
    right_press.taken |= EventDispatcherObject_HasAnyEventListeners(target, right_press.right_click, 0);
    right_press.heard |= EventDispatcherObject_HasAnyEventListeners(target, right_press.right_down, 0);
  }
  if (!right_press.context_menu || type != right_press.context_menu) {
    return air_orig_DispatchMouseEvent(target, type, bubbles, cancelable, x, y, related, delta, clicks,
                                       cancelled, g);
  }
  if (right_press.taken) {
    return 0;
  }

  right_press.wanted = 1;
  right_press.target = target;
  _Bool off = cancelled && *cancelled;
  _Bool result = air_orig_DispatchMouseEvent(target, type, bubbles, cancelable, x, y, related, delta, clicks,
                                             &off, g);
  if (off) {
    right_press.target = NULL;
  }
  if (cancelled) {
    *cancelled = off;
  }
  return result;
}

static char *object_at(void *display_list, int x, int y) {
  int point[2] = {x, y};
  return (char *)(uintptr_t)DisplayList_HitButton(display_list, point, 0);
}

/* A button of ActionScript 1 or 2 (a clip with onRelease too) has no ActionScript 3 object, and AIR then
   sends no event: Flash Player shows the menu there as well. The nearest parent that has an object gets the
   event. */
static void ask_parents(char *object, int x, int y) {
  char *character = object ? FIELD(object, SOBJECT_CHARACTER, char *) : NULL;
  if (!character || FIELD(character, CHARACTER_TYPE, int) == EDIT_TEXT || SObject_GetDisplayObject(object)) {
    return;
  }

  void *target = NULL;
  while (!target && (object = FIELD(object, SOBJECT_PARENT, char *))) {
    target = SObject_GetDisplayObject(object);
  }
  if (!target) {
    right_press.wanted = 1;
    return;
  }
  _Bool cancelled = 0;
  EventDispatcherObject_DispatchMouseEvent(target, right_press.context_menu, 1, 1, x, y, NULL, 0, 0,
                                           &cancelled, 0);
}

/* On a selectable text field without the focus, a right press gives it the focus and the caret
   (View::RightMouseDown does that) and shows no menu; on the one with the focus the menu is the Edit menu */
static void look_at_text(void *display_list, void *object, void *had_focus) {
  char *text = reflashed_selectable_text(object);
  if (!text || reflashed_focused_object(display_list) != object) {
    return;
  }
  if (had_focus == object) {
    right_press.edit_items = reflashed_edit_items(text);
  } else {
    right_press.wanted = 0;
  }
}

static void press_right(void *view, int x, int y, int clicks) {
  void *player = FIELD(view, VIEW_PLAYER, void *);
  void *had_focus = reflashed_focused_object(FIELD(view, VIEW_DISPLAY_LIST, void *));
  right_press = (typeof(right_press)){
      .context_menu = event_name(player, CONTEXT_MENU),
      .right_down = event_name(player, RIGHT_MOUSE_DOWN),
      .right_click = event_name(player, RIGHT_CLICK),
  };

  /* sends MouseEvent.CONTEXT_MENU, but not to a movie that listens for rightMouseDown */
  View_RightMouseDown(view, x, y, clicks);

  char *display_list = FIELD(view, VIEW_DISPLAY_LIST, void *);
  if (display_list && !right_press.wanted && !right_press.taken && !right_press.heard) {
    ask_parents(object_at(display_list, x, y), x, y);
  }
  right_press.context_menu = NULL;

  display_list = FIELD(view, VIEW_DISPLAY_LIST, void *);
  if (display_list && right_press.wanted) {
    look_at_text(display_list, object_at(display_list, x, y), had_focus);
    if (right_press.wanted) {
      reflashed_ctxmenu_open(player, display_list, x, y, right_press.target);
    }
  }
}

/* After a press of the right button: whether Flash Player would open its context menu
 * (reflashed_ctxmenu_items has the movie's items) */
int reflashed_ctxmenu_wanted(void) {
  return right_press.wanted;
}

int reflashed_ctxmenu_edit(void) {
  return right_press.edit_items;
}

/* ---- all buttons */

enum mouse_event { MOVE, LEFT_DOWN, LEFT_UP, RIGHT_DOWN, RIGHT_UP, MIDDLE_DOWN, MIDDLE_UP, WHEEL, LEAVE };

#define NOWHERE (-99999999)

struct mouse {
  int type, x, y, buttons;
};

static void handle(void *view, void *arg) {
  const struct mouse *mouse = arg;
  static int last_x = NOWHERE, last_y;
  if (!view) {
    return;
  }

  int type = mouse->type, x = mouse->x, y = mouse->y;
  reflashed_source_pixels(view, &x, &y);
  _Bool moved = x != last_x || y != last_y;
  last_x = x;
  last_y = y;
  _Bool is_button = type >= LEFT_DOWN && type <= MIDDLE_UP;
  int clicks = is_button && mouse->buttons >> 8 ? mouse->buttons >> 8 : 1;

  /* a click where the mouse already is brings no mouseMove */
  if (moved && (type == MOVE || type == LEFT_DOWN)) {
    View_MouseMove(view, x, y, type == LEFT_DOWN || (mouse->buttons & 1), 0);
  }
  switch (type) {
  case LEFT_DOWN: View_MouseDown(view, x, y, clicks); break;
  case LEFT_UP: View_MouseUp(view, x, y, clicks); break;
  case RIGHT_DOWN: press_right(view, x, y, clicks); break;
  case RIGHT_UP: View_RightMouseUp(view, x, y, clicks); break;
  case MIDDLE_DOWN: View_MiddleMouseDown(view, x, y, clicks); break;
  case MIDDLE_UP: View_MiddleMouseUp(view, x, y, clicks); break;
  case WHEEL: reflashed_wheel(view, x, y, mouse->buttons); break;
  case LEAVE: /* Event.MOUSE_LEAVE, mouseOut */
    View_CancelCapture(view, 1);
    last_x = NOWHERE;
    break;
  }

  /* The cursor for what is under the mouse now (a hand over buttons and links, an I-beam over text): AIR for
     iOS, which has none, never asks */
  reflashed_cursor_show(View_CalculateCursor(view));
}

/* A frame that is due runs before a press, as the player's timer would have run it in a native event loop.
 * Here the timer waits for the browser's next frame: otherwise the player runs the frame inside the press, in
 * the step that follows clip events, and a button that an onMouseDown has just shown is rolled over there and
 * then clicked by the same press. */
static void run_due_frame(void *player, void *arg) {
  (void)arg;
  CorePlayer_DoPlay(player, 1, 1);
}

/* Exported. type: enum mouse_event. buttons: those that are held (bit 0 left); for a press or a release
   + its click count << 8 (2 double, 3 triple click); for the wheel the delta in lines (up is positive) */
int reflashed_mouse(int type, int x, int y, int buttons) {
  struct mouse mouse = {type, x, y, buttons};
  if (type == LEFT_DOWN) {
    reflashed_enter_with(run_due_frame, NULL);
  }
  return reflashed_enter(handle, &mouse);
}

// The context menu of the movie. On a right-click AIR's View dispatches MouseEvent.CONTEXT_MENU (unless the
// movie listens for rightMouseDown); InteractiveObject.onContextMenuEvent, on the nearest object with a
// contextMenu, sets itself as the menu's owner, then calls menu.dispatchContextMenuSelect(e) and
// menu.display(stage, x, y), which land here. Then mouse.c calls reflashed_ctxmenu_open, which settles the
// menu, and the page (src/player/host/page/menu.ts) asks reflashed_ctxmenu_items() for what to show and has
// reflashed_ctxmenu_select_item() run an item.
//
// Which menu, as Flash Player 32 chooses it (CorePlayer::DoContextMenu, FindCustomContextMenu): the nearest
// object under the mouse with a menu, going up through its parents, then the main movie's own, even when
// nothing is under the mouse. ActionScript 2's menus are found here (context_menu_as2.c); in ActionScript 3
// the event above finds it, except the main movie's when the mouse is over nothing.
#include "context_menu.h"

typedef struct {
  char *chars;
  int length;
} StUTF8String;

void *PlayerScriptObject_splayer(void *object);
int PlayerAvmCore_constant(void *core, int constant);
_Bool EventDispatcherObject_DispatchMenuEvent(void *dispatcher, void *type, _Bool bubbles, _Bool cancelable,
                                              void *owner, void *target);
void CorePlayer_SetCustomContextMenuMouseTarget(void *player, void *target);
void *CorePlayer_GetCustomContextMenuMouseTarget(void *player);
uint32_t ArrayObject_getLength(void *array);
int ArrayObject_getUintProperty(void *array, uint32_t index);
void *StUTF8String_construct(void *utf8, void *string);
void *StUTF8String_destroy(void *utf8);
char *DisplayList_HitTest(void *display_list, int *point);
int DisplayList_HitButton(void *display_list, int *point, _Bool any);
void *SObject_GetInteractiveObject(void *sobject);
void InteractiveObject__setContextMenuOwner(void *interactive_object);

extern char ContextMenuObject_vtable[];
#define IS_CONTEXT_MENU(object) (*(char **)(object) == ContextMenuObject_vtable + 8)

// CorePlayer
#define PLAYER_AVM_CORE 60
#define PLAYER_MAIN_MOVIE 428  // its ScriptPlayer, which begins with its ScriptThread
#define PLAYER_MENU_OWNER 1652  // the InteractiveObject whose menu it is
// ScriptThread
#define THREAD_SOBJECT 56
// SObject
#define SOBJECT_PARENT 12
#define SOBJECT_CHARACTER 28
#define SOBJECT_DEPTH 32
// SCharacter
#define CHARACTER_TYPE 256
#define EVENT_TARGET 20  // EventObject
#define INTERACTIVE_SLOTS 88  // InteractiveObject: its six ActionScript slots, m_contextMenu one of them

enum { MENU_ITEM_SELECT = 40, MENU_SELECT = 41 };  // PlayerAvmCore's constants, for the events' names

enum { INNER_CHARACTER = 14 };  // a character type whose parent is the object that is meant

static void *displayed;  // the ActionScript 3 menu that asked to be shown, until reflashed_ctxmenu_open
static void *open_menu, *open_player;  // the ActionScript 3 menu that is open

// ContextMenuEvent
static void dispatch(void *player, void *dispatcher, int type, void *owner, void *target) {
  void *name = (void *)(uintptr_t)PlayerAvmCore_constant(FIELD(player, PLAYER_AVM_CORE, char *), type);
  EventDispatcherObject_DispatchMenuEvent(dispatcher, name, 0, 0, owner, target);
}

static void dispatch_menu_select(void *player, void *menu, void *owner, void *target) {
  CorePlayer_SetCustomContextMenuMouseTarget(player, target);
  if (owner && target) {
    dispatch(player, menu, MENU_SELECT, owner, target);
  }
}

void reflashed_ctxmenu_dispatch_select(void *menu, void *event) {
  void *player = PlayerScriptObject_splayer(menu);
  void *target = event ? FIELD(event, EVENT_TARGET, char *) : NULL;
  dispatch_menu_select(player, menu, FIELD(player, PLAYER_MENU_OWNER, char *), target);
}

void reflashed_ctxmenu_display(void *menu) {
  displayed = menu;
}

// customItems[index], or NULL when that is not a ContextMenuItem
static char *item_at(void *custom_items, uint32_t index) {
  int atom = ArrayObject_getUintProperty(custom_items, index);
  char *object = (char *)(uintptr_t)(atom & ~7);
  _Bool is_object = (atom & 7) == 1 && object;
  return is_object && IS_CONTEXT_MENU_ITEM(object) ? object : NULL;
}

static void read_menu(void *player, char *display_list, void *menu) {
  open_menu = menu;
  open_player = player;
  unsigned built_in = reflashed_ctxmenu_builtins(ContextMenuObject_get_builtInItems(menu));
  reflashed_ctxmenu_text_start(player, display_list, built_in);

  void *custom_items = FIELD(menu, MENU_CUSTOM_ITEMS, char *);
  uint32_t length = custom_items ? ArrayObject_getLength(custom_items) : 0;
  for (uint32_t i = 0; i < length && i < MAX_ITEMS; i++) {
    char *item = item_at(custom_items, i);
    if (!item) {
      continue;
    }
    void *caption = reflashed_ctxmenu_caption(item);
    StUTF8String utf8 = {0};
    if (caption) {
      StUTF8String_construct(&utf8, caption);
    }
    reflashed_ctxmenu_text_item((int)i, item[ITEM_SEPARATOR_BEFORE], item[ITEM_ENABLED], item[ITEM_VISIBLE],
                                utf8.chars, utf8.length);
    if (caption) {
      StUTF8String_destroy(&utf8);
    }
  }
}

// The SObject under the mouse whose menu is asked for first
static char *object_under_mouse(char *display_list, int version, int x, int y) {
  int point[2] = {x, y}, button_point[2] = {x, y};
  char *hit = DisplayList_HitTest(display_list, point);
  if (version >= 10) {
    char *button = (char *)(uintptr_t)DisplayList_HitButton(display_list, button_point, 1);
    if (button && (!hit || *(int *)(button + SOBJECT_DEPTH) > *(int *)(hit + SOBJECT_DEPTH))) {
      hit = button;
    }
  }
  char *character = hit ? FIELD(hit, SOBJECT_CHARACTER, char *) : NULL;
  if (character && *(int *)(character + CHARACTER_TYPE) == INNER_CHARACTER) {
    hit = FIELD(hit, SOBJECT_PARENT, char *);
  }
  if (!hit || !FIELD(hit, SOBJECT_THREAD, char *)) {
    hit = (char *)(uintptr_t)DisplayList_HitButton(display_list, button_point, 1);
  }
  return hit;
}

// Finds ActionScript 2's menu and the clip it is of, unless the ActionScript 3 menu that asked to be shown is
// nearer
static void *find_as2_menu(void *player, char *display_list, char *main_movie, int x, int y, void **clip) {
  int version = CorePlayer_CalcCorePlayerVersion(player);
  if (version <= 6) {
    return NULL;
  }
  char *under_mouse = object_under_mouse(display_list, version, x, y);
  for (char *object = under_mouse; object; object = FIELD(object, SOBJECT_PARENT, char *)) {
    if (displayed && SObject_GetInteractiveObject(object) == FIELD(player, PLAYER_MENU_OWNER, char *)) {
      break;
    }
    *clip = reflashed_ctxmenu_as2_clip(object);
    void *menu = reflashed_ctxmenu_as2_find(player, *clip);
    if (menu) {
      return menu;
    }
  }
  if (displayed || (under_mouse && version <= 7)) {
    return NULL;
  }
  *clip = reflashed_ctxmenu_as2_clip(main_movie);
  return reflashed_ctxmenu_as2_find(player, *clip);
}

// The main movie's own ActionScript 3 menu, when the event found none
static void *main_movie_menu(void *player, char *main_movie, void *target) {
  char *movie = main_movie ? SObject_GetInteractiveObject(main_movie) : NULL;
  for (int i = 0; movie && i < 6; i++) {
    char *slot = FIELD(movie, INTERACTIVE_SLOTS + 4 * i, char *);
    if (slot && IS_CONTEXT_MENU(slot)) {
      InteractiveObject__setContextMenuOwner(movie);
      dispatch_menu_select(player, slot, movie, target);
      return slot;
    }
  }
  return NULL;
}

// After a right press that opens a menu (mouse.c). target: what the contextMenu event went to, NULL when a
// listener cancelled it: then the movie's menu is as the event left it
void reflashed_ctxmenu_open(void *player, char *display_list, int x, int y, void *target) {
  open_menu = NULL;
  reflashed_ctxmenu_as2_forget();

  char *main_thread = FIELD(player, PLAYER_MAIN_MOVIE, char *);
  char *main_movie = main_thread ? FIELD(main_thread, THREAD_SOBJECT, char *) : NULL;
  void *clip = NULL;
  void *menu = find_as2_menu(player, display_list, main_movie, x, y, &clip);
  if (menu) {
    displayed = NULL;
    reflashed_ctxmenu_as2_open(player, display_list, menu, clip);
    return;
  }
  if (!displayed && target) {
    displayed = main_movie_menu(player, main_movie, target);
  }
  if (displayed) {
    read_menu(player, display_list, displayed);
  } else {
    reflashed_ctxmenu_text_start(player, display_list, ALL_BUILT_IN_ITEMS);
  }
  displayed = NULL;
}

// Runs a custom item of the menu last read (Flash Player's MenuItemEventManager::DispatchSelectEvent)
int reflashed_ctxmenu_select_item(int index) {
  if (reflashed_ctxmenu_as2_is_open()) {
    return reflashed_ctxmenu_as2_select(index);
  }
  if (!open_menu || !open_player) {
    return 0;
  }
  void *custom_items = FIELD(open_menu, MENU_CUSTOM_ITEMS, char *);
  if (!custom_items || index < 0 || (uint32_t)index >= ArrayObject_getLength(custom_items)) {
    return 0;
  }
  char *item = item_at(custom_items, index);
  void *owner = FIELD(open_player, PLAYER_MENU_OWNER, char *);
  void *target = CorePlayer_GetCustomContextMenuMouseTarget(open_player);
  if (!item || !item[ITEM_ENABLED] || !owner || !target) {
    return 0;
  }
  dispatch(open_player, item, MENU_ITEM_SELECT, owner, target);
  CorePlayer_DoURLRequests(open_player, 0);
  return 1;
}

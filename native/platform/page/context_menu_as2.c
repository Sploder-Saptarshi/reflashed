// ActionScript 2's context menus: a clip's `menu` property, which AIR has no code for. As in Flash Player 32
// (AddCustomMenuItemsAS2, MenuItemEventManagerAS2), the menu's onSelect(clip, menu) is called and then its
// items are read; choosing an item calls its onSelect(clip, item).
#include "context_menu.h"

typedef struct {
  char *chars;
  int length, capacity;
} FlashString;

// (ARM C++ ABI: constructors and destructors return this)
void *GCRoot_construct(void *root, void *gc, const void *start, size_t size);
int CorePlayer_GetWeakRefForScriptObject(void *player, void *object);
_Bool CorePlayer_GetVariableOf(void *player, int weak, const char *name, int *value, uint32_t flags,
                               void *object);
void *CorePlayer_ToObject(void *player, const int *atom);
_Bool CorePlayer_ToBoolean(void *player, const int *atom);
void CorePlayer_ToFlashString(void *player, const int *atom, FlashString *string);
void CorePlayer_PushScriptAtom(void *player, const int *atom);
void CorePlayer_PopAndDiscard(void *player);
_Bool CorePlayer_DoCallFunction(void *player, void *self, void *thread, const char *name, int argument_count,
                                _Bool flag, void *function, uint32_t flags, int options);
void CorePlayer_DoActions(void *player, _Bool flag);
void FlashString_Clear(FlashString *string);
void *ScriptAtom_construct(int *atom);
void *ScriptAtom_destroy(int *atom);
int ScriptAtom_GetType(const int *atom);
void *ScriptAtom_GetScriptObject(const int *atom);
void ScriptAtom_SetScriptObject(int *atom, void *object);
int ScriptObject_GetLength(void *object);
void ScriptObject_GetAt(void *object, int index, int *value);

#define THREAD_OBJECT 152  // ScriptThread: its ActionScript object

// ScriptAtom::GetType
enum { UNDEFINED = -1, STRING = 4, STRING_CONSTANT = 5, OBJECT = 6, BOOLEAN = 0x12 };

// The open menu: the clip it is of, and each item with its onSelect. A GCRoot covers it, so that the
// collector keeps the objects.
static struct {
  void *clip, *item[MAX_ITEMS], *on_select[MAX_ITEMS];
} open_menu;

static void *open_player;  // NULL: no ActionScript 2 menu is open

static void keep_from_collector(void) {
  static void *rooted_in;
  static int root[32];
  void *gc = GC_GetActiveGC();
  if (rooted_in != gc) {
    rooted_in = gc;
    GCRoot_construct(root, gc, &open_menu, sizeof open_menu);
  }
}

// value = object[name]; answers its type
static int get(void *player, void *object, const char *name, int *value) {
  volatile int weak = CorePlayer_GetWeakRefForScriptObject(player, object);
  if (!weak || !CorePlayer_GetVariableOf(player, weak, name, value, 0, NULL)) {
    return UNDEFINED;
  }
  return ScriptAtom_GetType(value);
}

static void *get_object(void *player, void *object, const char *name) {
  int value;
  ScriptAtom_construct(&value);
  void *result = get(player, object, name, &value) == OBJECT ? ScriptAtom_GetScriptObject(&value) : NULL;
  ScriptAtom_destroy(&value);
  return result;
}

static _Bool get_boolean(void *player, void *object, const char *name, _Bool otherwise) {
  int value;
  ScriptAtom_construct(&value);
  _Bool result = get(player, object, name, &value) == BOOLEAN ? CorePlayer_ToBoolean(player, &value)
                                                              : otherwise;
  ScriptAtom_destroy(&value);
  return result;
}

static void push_object(void *player, void *object) {
  int value;
  ScriptAtom_construct(&value);
  ScriptAtom_SetScriptObject(&value, object);
  CorePlayer_PushScriptAtom(player, &value);
  ScriptAtom_destroy(&value);
}

static void call_on_select(void *player, void *on_select, void *clip, void *menu_or_item) {
  push_object(player, menu_or_item);
  push_object(player, clip);
  if (CorePlayer_DoCallFunction(player, NULL, NULL, "onSelect", 2, 0, on_select, 0, 0)) {
    CorePlayer_DoActions(player, 1);
  }
  CorePlayer_PopAndDiscard(player);
}

void *reflashed_ctxmenu_as2_clip(void *sobject) {
  void *thread = sobject ? FIELD(sobject, SOBJECT_THREAD, char *) : NULL;
  return thread ? FIELD(thread, THREAD_OBJECT, char *) : NULL;
}

void *reflashed_ctxmenu_as2_find(void *player, void *clip) {
  int value;
  ScriptAtom_construct(&value);
  void *menu = clip && get(player, clip, "menu", &value) != UNDEFINED ? CorePlayer_ToObject(player, &value)
                                                                      : NULL;
  ScriptAtom_destroy(&value);
  return menu;
}

static unsigned built_in_items(void *player, void *menu) {
  static const char *const names[] = {"save", "zoom",   "quality",      "play",
                                      "loop", "rewind", "forward_back", "print"};
  void *volatile switches = get_object(player, menu, "builtInItems");
  unsigned bits = ALL_BUILT_IN_ITEMS;
  for (int i = 1; switches && i < 8; i++) {  // Flash Player does not ask for save
    if (!get_boolean(player, switches, names[i], 1)) {
      bits &= ~(1u << i);
    }
  }
  return bits;
}

// Reads the item into place `index` of the open menu, if it has a caption and an onSelect
static _Bool read_item(void *player, void *item, int index) {
  int caption;
  _Bool read = 0;
  open_menu.item[index] = item;
  ScriptAtom_construct(&caption);
  int type = get(player, item, "caption", &caption);
  if ((type == STRING || type == STRING_CONSTANT) &&
      (open_menu.on_select[index] = get_object(player, item, "onSelect"))) {
    FlashString string = {0};
    CorePlayer_ToFlashString(player, &caption, &string);
    reflashed_ctxmenu_text_item(
        index, get_boolean(player, item, "separatorBefore", 0), get_boolean(player, item, "enabled", 0),
        get_boolean(player, item, "visible", 1), string.chars, string.chars ? string.length : 0);
    FlashString_Clear(&string);
    read = 1;
  }
  ScriptAtom_destroy(&caption);
  return read;
}

// The volatile pointers are on the stack, where the collector looks for them
void reflashed_ctxmenu_as2_open(void *player, char *display_list, void *menu, void *clip) {
  void *volatile kept_menu = menu, *volatile kept = NULL;
  keep_from_collector();
  open_menu.clip = clip;
  open_player = player;
  if ((kept = get_object(player, kept_menu, "onSelect"))) {
    call_on_select(player, kept, clip, kept_menu);
  }
  reflashed_ctxmenu_text_start(player, display_list, built_in_items(player, kept_menu));

  kept = get_object(player, kept_menu, "customItems");
  int length = kept ? ScriptObject_GetLength(kept) : 0;
  for (int i = 0, count = 0; i < length && count < MAX_ITEMS; i++) {
    int element;
    ScriptAtom_construct(&element);
    ScriptObject_GetAt(kept, i, &element);
    void *item = ScriptAtom_GetType(&element) == OBJECT ? ScriptAtom_GetScriptObject(&element) : NULL;
    if (item && read_item(player, item, count)) {
      count++;
    }
    ScriptAtom_destroy(&element);
  }
}

void reflashed_ctxmenu_as2_forget(void) {
  open_player = open_menu.clip = NULL;
  for (int i = 0; i < MAX_ITEMS; i++) {
    open_menu.item[i] = open_menu.on_select[i] = NULL;
  }
}

_Bool reflashed_ctxmenu_as2_is_open(void) {
  return open_player != NULL;
}

_Bool reflashed_ctxmenu_as2_select(int index) {
  if (index < 0 || index >= MAX_ITEMS || !open_menu.on_select[index]) {
    return 0;
  }
  call_on_select(open_player, open_menu.on_select[index], open_menu.clip, open_menu.item[index]);
  CorePlayer_DoURLRequests(open_player, 0);
  return 1;
}

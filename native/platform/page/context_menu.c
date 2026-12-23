// The context menu of the movie. On a right-click AIR's View dispatches MouseEvent.CONTEXT_MENU (unless the
// movie listens for rightMouseDown); InteractiveObject.onContextMenuEvent, on the nearest object with a
// contextMenu, sets itself as the menu's owner (CorePlayer+1652), then calls
// menu.dispatchContextMenuSelect(e) and menu.display(stage, x, y), which land here. The page
// (src/player/host/page/menu.ts) then asks reflashed_ctxmenu_items() for what to show, and
// reflashed_ctxmenu_select_item() runs an item.
#include "context_menu.h"

void *PlayerScriptObject_splayer(void *o);
int PlayerAvmCore_constant(void *core, int c);
_Bool EventDispatcherObject_DispatchMenuEvent(void *o, void *type, _Bool bubbles, _Bool cancelable,
                                              void *owner, void *target);
void CorePlayer_SetCustomContextMenuMouseTarget(void *cp, void *t);
void *CorePlayer_GetCustomContextMenuMouseTarget(void *cp);
void CorePlayer_DoURLRequests(void *cp, _Bool b);
uint32_t ArrayObject_getLength(void *a);
int ArrayObject_getUintProperty(void *a, uint32_t i);
// (ARM C++ ABI: constructors and destructors return this)
void *StUTF8String_construct(void *st, void *s);
void *StUTF8String_destroy(void *st);
#define CP_AVMCORE 60  // CorePlayer: PlayerAvmCore*
#define CP_MENU_OWNER 1652  // CorePlayer: InteractiveObject* (InteractiveObject::_setContextMenuOwner)
#define K_MENU_ITEM_SELECT 40
#define K_MENU_SELECT 41
#define EV_TARGET 20  // EventObject: target
static void *cm_menu;  // the menu that asked to be shown, until reflashed_ctxmenu_open reads it

static void *avmcore(void *cp) {
  return *(void **)((char *)cp + CP_AVMCORE);
}

// ContextMenuEvent.MENU_SELECT
static void menu_select(void *cp, void *menu, void *owner, void *target) {
  CorePlayer_SetCustomContextMenuMouseTarget(cp, target);
  if (owner && target) {
    EventDispatcherObject_DispatchMenuEvent(
        menu, (void *)(uintptr_t)PlayerAvmCore_constant(avmcore(cp), K_MENU_SELECT), 0, 0, owner, target);
  }
}

void reflashed_ctxmenu_dispatch_select(void *menu, void *event) {
  void *cp = PlayerScriptObject_splayer(menu);
  void *target = event ? *(void **)((char *)event + EV_TARGET) : NULL,
       *owner = *(void **)((char *)cp + CP_MENU_OWNER);
  menu_select(cp, menu, owner, target);
}

void reflashed_ctxmenu_display(void *menu) {
  cm_menu = menu;
}

// ---- which menu, as Flash Player 32 chooses it (CorePlayer::DoContextMenu, FindCustomContextMenu,
// AddCustomMenuItemsAS2): the nearest object under the mouse with a menu, going up through its parents, then
// the main movie's own, even when nothing is under the mouse. In ActionScript 2 that is a clip's `menu`
// property, which AIR has no code for: it is found here, its onSelect(clip, menu) called, and its items read.
// In ActionScript 3 the event above finds it, except the main movie's when the mouse is over nothing.
// Stage.showMenu / showDefaultContextMenu false hides the built-in items (up to Print...) and keeps the
// movie's own. mouse.c calls reflashed_ctxmenu_open after a right press that opens a menu.
void *GCRoot_construct(void *root, void *gc, const void *p, size_t n);
int CorePlayer_GetWeakRefForScriptObject(void *cp, void *o);
_Bool CorePlayer_GetVariableOf(void *cp, int weak, const char *name, int *out, uint32_t flags, void *o);
void *CorePlayer_ToObject(void *cp, const int *a);
_Bool CorePlayer_ToBoolean(void *cp, const int *a);

typedef struct {
  char *s;
  int len, cap;
} FlashString;

void CorePlayer_ToFlashString(void *cp, const int *a, FlashString *s);
void FlashString_Clear(FlashString *s);
void *ScriptAtom_construct(int *a);
void *ScriptAtom_destroy(int *a);
int ScriptAtom_GetType(const int *a);
void *ScriptAtom_GetScriptObject(const int *a);
void ScriptAtom_SetScriptObject(int *a, void *o);
int ScriptObject_GetLength(void *o);
void ScriptObject_GetAt(void *o, int i, int *out);
void CorePlayer_PushScriptAtom(void *cp, const int *a);
void CorePlayer_PopAndDiscard(void *cp);
_Bool CorePlayer_DoCallFunction(void *cp, void *self, void *thread, const char *name, int argc, _Bool b,
                                void *fn, uint32_t flags, int opt);
void CorePlayer_DoActions(void *cp, _Bool b);
int CorePlayer_CalcCorePlayerVersion(void *cp);
char *DisplayList_HitTest(void *dl, int *pt);
int DisplayList_HitButton(void *dl, int *pt, _Bool b);
void *SObject_GetInteractiveObject(void *so);
void InteractiveObject__setContextMenuOwner(void *io);
extern char ContextMenuObject_vtable[];
#define AT(o, n) (*(char **)((char *)(o) + (n)))
#define SO_PARENT 12  // SObject
#define SO_CHAR 28
#define SO_DEPTH 32
#define SO_THREAD 144
#define CH_TYPE 256  // SCharacter
#define ST_SOBJECT 56  // ScriptThread: its SObject
#define ST_OBJECT 152  //               its ActionScript object
#define CP_SPLAYER 428  // CorePlayer: the main movie's ScriptPlayer (its ScriptThread at offset 0)
#define DL_MENU 481  // DisplayList: Stage.showMenu
#define IO_SLOTS 88  // InteractiveObject: its six ActionScript slots, m_contextMenu one of them
// ScriptAtom types: 4 and 5 strings
#define T_OBJECT 6
#define T_BOOLEAN 0x12
#define MAXI 64  // items passed to the page, which shows at most 15

// the open ActionScript 2 menu, kept from the collector: the clip's object, then each item and its onSelect
static struct {
  void *clip, *item[MAXI], *fn[MAXI];
} as2;

static void *as2_cp, *cm_shown, *cm_shown_core;
static int cm_open;
static char cm_text[32768];
static int cm_n;

static void put(char c) {
  if (cm_n < (int)sizeof cm_text - 1) {
    cm_text[cm_n++] = c;
  }
}

static void putn(unsigned v) {
  if (v >= 10) {
    putn(v / 10);
  }
  put('0' + v % 10);
}

static void put_item(int i, _Bool sep, _Bool on, _Bool vis, const char *s, int n) {
  putn(i);
  put('\t');
  put('0' + (sep | on << 1 | vis << 2));
  put('\t');
  for (int k = 0; k < n && k < 1024; k++) {
    put(s[k] == '\n' || s[k] == '\t' ? ' ' : s[k]);
  }
  put('\n');
}

static int get(void *cp, void *o, const char *name, int *a) {  // o[name], its type
  volatile int weak = CorePlayer_GetWeakRefForScriptObject(cp, o);
  if (!weak || !CorePlayer_GetVariableOf(cp, weak, name, a, 0, NULL)) {
    return -1;
  }
  return ScriptAtom_GetType(a);
}

static void *get_obj(void *cp, void *o, const char *name) {
  int a;
  ScriptAtom_construct(&a);
  void *r = get(cp, o, name, &a) == T_OBJECT ? ScriptAtom_GetScriptObject(&a) : NULL;
  ScriptAtom_destroy(&a);
  return r;
}

static _Bool get_bool(void *cp, void *o, const char *name, _Bool none) {
  int a;
  ScriptAtom_construct(&a);
  if (get(cp, o, name, &a) == T_BOOLEAN) {
    none = CorePlayer_ToBoolean(cp, &a);
  }
  ScriptAtom_destroy(&a);
  return none;
}

static void *as2_object(void *so) {
  void *th = so ? AT(so, SO_THREAD) : NULL;
  return th ? AT(th, ST_OBJECT) : NULL;
}

static void *as2_menu(void *cp, void *obj) {
  int a;
  ScriptAtom_construct(&a);
  void *r = obj && get(cp, obj, "menu", &a) >= 0 ? CorePlayer_ToObject(cp, &a) : NULL;
  ScriptAtom_destroy(&a);
  return r;
}

static void as2_call(void *cp, void *fn, void *second, void *first) {  // fn(first, second)
  int a;
  ScriptAtom_construct(&a);
  ScriptAtom_SetScriptObject(&a, second);
  CorePlayer_PushScriptAtom(cp, &a);
  ScriptAtom_SetScriptObject(&a, first);
  CorePlayer_PushScriptAtom(cp, &a);
  ScriptAtom_destroy(&a);
  if (CorePlayer_DoCallFunction(cp, NULL, NULL, "onSelect", 2, 0, fn, 0, 0)) {
    CorePlayer_DoActions(cp, 1);
  }
  CorePlayer_PopAndDiscard(cp);
}

static void head(unsigned bits, void *cp, char *dl) {
  put('B');
  putn(dl[DL_MENU] ? bits : 0);
  put(' ');
  putn(CorePlayer_CalcCorePlayerVersion(cp));
  put('\n');
}

static void as2_items(void *cp, char *dl, void *m, void *clip) {
  // a GCRoot over as2, made once for the player's collector
  static void *rooted;
  static int root[32];
  void *gc = GC_GetActiveGC();
  if (rooted != gc) {
    rooted = gc;
    GCRoot_construct(root, gc, &as2, sizeof as2);
  }
  void *volatile menu = m, *volatile v = NULL;
  as2.clip = clip;
  as2_cp = cp;
  if ((v = get_obj(cp, m, "onSelect"))) {
    as2_call(cp, v, m, clip);
  }
  static const char *const N[8] = {0, "zoom", "quality", "play", "loop", "rewind", "forward_back", "print"};
  unsigned bits = 255;
  if ((v = get_obj(cp, menu, "builtInItems"))) {
    for (int i = 1; i < 8; i++) {
      if (!get_bool(cp, v, N[i], 1)) {
        bits &= ~(1u << i);
      }
    }
  }
  head(bits, cp, dl);
  int n = 0, len = (v = get_obj(cp, menu, "customItems")) ? ScriptObject_GetLength(v) : 0;
  for (int i = 0; i < len && n < MAXI; i++) {
    int a;
    ScriptAtom_construct(&a);
    ScriptObject_GetAt(v, i, &a);
    void *it = ScriptAtom_GetType(&a) == T_OBJECT ? ScriptAtom_GetScriptObject(&a) : NULL;
    if (it) {
      as2.item[n] = it;
      if ((get(cp, it, "caption", &a) | 1) == 5 && (as2.fn[n] = get_obj(cp, it, "onSelect"))) {
        FlashString s = {0};
        CorePlayer_ToFlashString(cp, &a, &s);
        put_item(n++, get_bool(cp, it, "separatorBefore", 0), get_bool(cp, it, "enabled", 0),
                 get_bool(cp, it, "visible", 1), s.s, s.s ? s.len : 0);
        FlashString_Clear(&s);
      }
    }
    ScriptAtom_destroy(&a);
  }
}

static void as3_items(void *cp, char *dl, void *m) {
  cm_shown = m;
  cm_shown_core = cp;
  head(reflashed_ctxmenu_builtins(ContextMenuObject_get_builtInItems(m)), cp, dl);
  void *arr = AT(m, CM_CUSTOM);
  uint32_t len = arr ? ArrayObject_getLength(arr) : 0;
  for (uint32_t i = 0; i < len && i < MAXI; i++) {
    int a = ArrayObject_getUintProperty(arr, i);
    if ((a & 7) != 1 || a == 1) {
      continue;
    }
    char *it = (char *)(uintptr_t)(a & ~7);
    if (!IS_CMI(it)) {
      continue;
    }
    void *cap = reflashed_ctxmenu_caption(it);

    struct {
      char *p;
      int n;
    } st = {0};

    if (cap) {
      StUTF8String_construct(&st, cap);
    }
    put_item(i, it[CMI_SEP], it[CMI_ENABLED], it[CMI_VISIBLE], st.p, st.n);
    if (cap) {
      StUTF8String_destroy(&st);
    }
  }
}

// target: what the contextMenu event went to (NULL when a listener cancelled it: then the movie's menu is as
// the event left it)
void reflashed_ctxmenu_open(void *cp, char *dl, int x, int y, void *target) {
  cm_n = 0;
  cm_open = 1;
  as2_cp = NULL;
  as2.clip = NULL;
  cm_shown = NULL;
  for (int i = 0; i < MAXI; i++) {
    as2.item[i] = as2.fn[i] = NULL;
  }
  char *splayer = AT(cp, CP_SPLAYER), *root = splayer ? AT(splayer, ST_SOBJECT) : NULL;
  int ver = CorePlayer_CalcCorePlayerVersion(cp);
  void *m = NULL, *clip = NULL;
  if (ver > 6) {
    int pt[2] = {x, y}, p2[2] = {x, y};
    char *hit = DisplayList_HitTest(dl, pt);
    if (ver >= 10) {
      char *b = (char *)(uintptr_t)DisplayList_HitButton(dl, p2, 1);
      if (b && (!hit || *(int *)(b + SO_DEPTH) > *(int *)(hit + SO_DEPTH))) {
        hit = b;
      }
    }
    if (hit && AT(hit, SO_CHAR) && *(int *)(AT(hit, SO_CHAR) + CH_TYPE) == 14) {
      hit = AT(hit, SO_PARENT);
    }
    if (!hit || !AT(hit, SO_THREAD)) {
      hit = (char *)(uintptr_t)DisplayList_HitButton(dl, p2, 1);
    }
    _Bool any = hit != NULL;
    for (; hit && !m; hit = AT(hit, SO_PARENT)) {
      // ActionScript 3's is nearer
      if (cm_menu && SObject_GetInteractiveObject(hit) == *(void **)((char *)cp + CP_MENU_OWNER)) {
        break;
      }
      m = as2_menu(cp, clip = as2_object(hit));
    }
    if (!m && !cm_menu && (!any || ver > 7)) {
      m = as2_menu(cp, clip = as2_object(root));
    }
  }
  if (m) {
    cm_menu = NULL;
    as2_items(cp, dl, m, clip);
  } else {
    char *io = !cm_menu && target && root ? SObject_GetInteractiveObject(root) : NULL;
    for (int i = 0; io && i < 6; i++) {
      char *q = AT(io, IO_SLOTS + 4 * i);
      if (!q || *(char **)q != ContextMenuObject_vtable + 8) {
        continue;
      }
      InteractiveObject__setContextMenuOwner(io);
      cm_menu = q;
      menu_select(cp, q, io, target);
      break;
    }
    if (cm_menu) {
      as3_items(cp, dl, cm_menu);
    } else {
      head(255, cp, dl);
    }
    cm_menu = NULL;
  }
  cm_text[cm_n] = 0;
}

// the menu to open as text for the page: "B<built-in bits> <the movie's version>\n", then
// "<index>\t<flags>\t<caption>\n" per custom item, flags bit 0 separatorBefore, bit 1 enabled, bit 2 visible.
// The page (src/player/host/page/menu.ts) applies the caption rules.
const char *reflashed_ctxmenu_items(void) {
  int o = cm_open;
  cm_open = 0;
  return o ? cm_text : NULL;
}

// run custom item <index> of the menu last read (MenuItemEventManagerAS2's and AS3's DispatchSelectEvent)
int reflashed_ctxmenu_select_item(int index) {
  if (as2_cp) {
    if (index < 0 || index >= MAXI || !as2.fn[index]) {
      return 0;
    }
    as2_call(as2_cp, as2.fn[index], as2.item[index], as2.clip);
    CorePlayer_DoURLRequests(as2_cp, 0);
    return 1;
  }
  void *m = cm_shown, *cp = cm_shown_core;
  if (!m || !cp) {
    return 0;
  }
  void *arr = *(void **)((char *)m + CM_CUSTOM);
  if (!arr || index < 0 || (uint32_t)index >= ArrayObject_getLength(arr)) {
    return 0;
  }
  int a = ArrayObject_getUintProperty(arr, index);
  if ((a & 7) != 1 || a == 1) {
    return 0;
  }
  char *it = (char *)(uintptr_t)(a & ~7);
  if (!IS_CMI(it) || !it[CMI_ENABLED]) {
    return 0;
  }
  void *owner = *(void **)((char *)cp + CP_MENU_OWNER),
       *target = CorePlayer_GetCustomContextMenuMouseTarget(cp);
  if (!owner || !target) {
    return 0;
  }
  EventDispatcherObject_DispatchMenuEvent(
      it, (void *)(uintptr_t)PlayerAvmCore_constant(avmcore(cp), K_MENU_ITEM_SELECT), 0, 0, owner, target);
  CorePlayer_DoURLRequests(cp, 0);
  return 1;
}

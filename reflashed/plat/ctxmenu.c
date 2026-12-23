// flash.ui.ContextMenu, ContextMenuItem and ContextMenuBuiltInItems: AIR for iOS ships these AS3 classes as
// stubs (isSupported false, every property null), though the C++ ContextMenuObject and ContextMenuItemObject
// are compiled in. tools/air/lcabc.py makes their properties native in its copy of avmglue's ABC and gives
// the two constructors real bodies; these thunks bind the properties (lconn.c's air_fillInMethods registers
// them). Field offsets are AIR's armv7 layout. The built-in item switches (save, zoom, quality, ...) have no
// field in AIR's object: they are kept here, per object, and src/player/host/menu.ts (via air_ctxmenu_*)
// reads them when the menu opens.
#include <stdint.h>
#include <stddef.h>

typedef uintptr_t (*GprMethodProc)(void *env, int32_t argc, uint32_t *argv);
extern const int air_cm_ids[38];  // generated (lcabc.py), in the order of thunks[] below

void *_ZN7avmplus17ContextMenuObject16get_builtInItemsEv(void *o);
void _ZN4MMgc2GC14WriteBarrierRCEPKvS2_(void *address, const void *value);
void *_ZN4MMgc2GC11GetActiveGCEv(void);
void _ZN7avmplus7AvmCore16atomWriteBarrierEPN4MMgc2GCEPKvPii(void *gc, const void *container, int *address,
                                                             int atom);

#define UNDEF 4
#define THIS ((char *)argv[0])
// (the C++ set_builtInItems also calls method 35 of the class, which in this ABC is hideBuiltInItems)
#define CM_BUILTIN 60  // ContextMenuObject: GCMember<ContextMenuBuiltInItemsObject> builtInItems
#define CM_CUSTOM 64  // ContextMenuObject: GCMember<ArrayObject> customItems
#define CM_LINK 68  //                    GCMember<URLRequestObject> link
#define CM_CBMENU 72  //                    bool clipboardMenu
#define CM_CBITEMS 76  //                    GCMember<ContextMenuClipboardItemsObject> clipboardItems
#define CMI_SEP 64  // ContextMenuItemObject: bool separatorBefore
#define CMI_VISIBLE 65  //                        bool visible
#define CMI_ENABLED 66  //                        (padding: enabled, kept here)
// The caption and enabled flag live in AIR's platform menu item (CTMenuItem), whose iOS methods keep nothing,
// so the caption goes in MenuItemObject's data atom (NativeMenuItem.data, a stub in AIR's ABC) and enabled in
// padding.
#define MI_DATA 52  // MenuItemObject: AtomWB data

// built-in item switches, per ContextMenuBuiltInItems object (bit i = item i of save zoom quality play loop
// rewind forwardAndBack print): a small table, the oldest entry giving way when it is full
#define NB 512

static struct {
  void *o;
  unsigned char bits;
} bi[NB];

static int bi_next;

static int bi_find(void *o, int make) {
  for (int i = 0; i < NB; i++) {
    if (bi[i].o == o) {
      return i;
    }
  }
  if (!make) {
    return -1;
  }
  int i = bi_next++ % NB;
  bi[i].o = o;
  bi[i].bits = 0xff;
  return i;
}

// for the menu
unsigned air_ctxmenu_builtins(void *o) {
  int i = o ? bi_find(o, 0) : -1;
  return i < 0 ? 0xff : bi[i].bits;
}

static uintptr_t t_bi_get(void *e, int32_t argc, uint32_t *argv) {
  return (uintptr_t)_ZN7avmplus17ContextMenuObject16get_builtInItemsEv(THIS);
}

static uintptr_t t_bi_set(void *e, int32_t argc, uint32_t *argv) {
  _ZN4MMgc2GC14WriteBarrierRCEPKvS2_(THIS + CM_BUILTIN, (void *)argv[1]);
  return UNDEF;
}

static uintptr_t t_ci_get(void *e, int32_t argc, uint32_t *argv) {
  return *(uintptr_t *)(THIS + CM_CUSTOM);
}

static uintptr_t t_ci_set(void *e, int32_t argc, uint32_t *argv) {
  _ZN4MMgc2GC14WriteBarrierRCEPKvS2_(THIS + CM_CUSTOM, (void *)argv[1]);
  return UNDEF;
}

#define REF(name, off)                                                     \
  static uintptr_t t_##name##_get(void *e, int32_t argc, uint32_t *argv) { \
    return *(uintptr_t *)(THIS + off);                                     \
  }                                                                        \
  static uintptr_t t_##name##_set(void *e, int32_t argc, uint32_t *argv) { \
    _ZN4MMgc2GC14WriteBarrierRCEPKvS2_(THIS + off, (void *)argv[1]);       \
    return UNDEF;                                                          \
  }

REF(link, CM_LINK) REF(cbi, CM_CBITEMS) static uintptr_t t_cbm_get(void *e, int32_t argc, uint32_t *argv) {
  return *(unsigned char *)(THIS + CM_CBMENU);
}

static uintptr_t t_cbm_set(void *e, int32_t argc, uint32_t *argv) {
  *(unsigned char *)(THIS + CM_CBMENU) = argv[1] != 0;
  return UNDEF;
}

// Flash Player keeps only Settings and About
static uintptr_t t_hide(void *e, int32_t argc, uint32_t *argv) {
  void *b = _ZN7avmplus17ContextMenuObject16get_builtInItemsEv(THIS);
  if (b) {
    bi[bi_find(b, 1)].bits = 0;
  }
  return UNDEF;
}

static uintptr_t t_cap_get(void *e, int32_t argc, uint32_t *argv) {
  int a = *(int *)(THIS + MI_DATA);
  return (a & 7) == 2 ? (uintptr_t)(a & ~7) : 0;
}

static uintptr_t t_cap_set(void *e, int32_t argc, uint32_t *argv) {
  // String atom (kStringType 2), or null (kObjectType 1 with no pointer)
  int a = argv[1] ? (int)(argv[1] | 2) : 1;
  _ZN7avmplus7AvmCore16atomWriteBarrierEPN4MMgc2GCEPKvPii(_ZN4MMgc2GC11GetActiveGCEv(), THIS,
                                                          (int *)(THIS + MI_DATA), a);
  return UNDEF;
}

void *air_ctxmenu_caption(void *item) {
  int a = *(int *)((char *)item + MI_DATA);
  return (a & 7) == 2 ? (void *)(uintptr_t)(a & ~7) : 0;
}

static uintptr_t t_sep_get(void *e, int32_t argc, uint32_t *argv) {
  return *(unsigned char *)(THIS + CMI_SEP);
}

static uintptr_t t_sep_set(void *e, int32_t argc, uint32_t *argv) {
  *(unsigned char *)(THIS + CMI_SEP) = argv[1] != 0;
  return UNDEF;
}

static uintptr_t t_vis_get(void *e, int32_t argc, uint32_t *argv) {
  return *(unsigned char *)(THIS + CMI_VISIBLE);
}

static uintptr_t t_vis_set(void *e, int32_t argc, uint32_t *argv) {
  *(unsigned char *)(THIS + CMI_VISIBLE) = argv[1] != 0;
  return UNDEF;
}

// (enabled is NativeMenuItem's: only a ContextMenuItemObject has the padding byte, so any other menu item
// answers true)
extern char _ZTVN7avmplus21ContextMenuItemObjectE[];
#define IS_CMI(p) (*(char **)(p) == _ZTVN7avmplus21ContextMenuItemObjectE + 8)

static uintptr_t t_en_get(void *e, int32_t argc, uint32_t *argv) {
  return IS_CMI(THIS) ? *(unsigned char *)(THIS + CMI_ENABLED) : 1;
}

static uintptr_t t_en_set(void *e, int32_t argc, uint32_t *argv) {
  if (IS_CMI(THIS)) {
    *(unsigned char *)(THIS + CMI_ENABLED) = argv[1] != 0;
  }
  return UNDEF;
}

#define BIT(n)                                                           \
  static uintptr_t t_b##n##_get(void *e, int32_t argc, uint32_t *argv) { \
    return (air_ctxmenu_builtins(THIS) >> n) & 1;                        \
  }                                                                      \
  static uintptr_t t_b##n##_set(void *e, int32_t argc, uint32_t *argv) { \
    int i = bi_find(THIS, 1);                                            \
    if (argv[1])                                                         \
      bi[i].bits |= 1 << n;                                              \
    else                                                                 \
      bi[i].bits &= ~(1 << n);                                           \
    return UNDEF;                                                        \
  }
BIT(0)
BIT(1)
BIT(2) BIT(3) BIT(4) BIT(5) BIT(6) BIT(7)

    // ---- the menu: on a right-click AIR's View dispatches MouseEvent.CONTEXT_MENU (unless the movie listens
    // for rightMouseDown); InteractiveObject.onContextMenuEvent, on the nearest object with a contextMenu,
    // sets itself as the menu's owner (CorePlayer+1652), then calls menu.dispatchContextMenuSelect(e) and
    // menu.display(stage, x, y), which land here. The page (src/player/host/menu.ts) then asks
    // air_ctxmenu_items() for what to show, and air_ctxmenu_select_item() runs an item.
    void *_ZNK7avmplus18PlayerScriptObject7splayerEv(void *o);
int _ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE(void *core, int c);
_Bool _ZN7avmplus21EventDispatcherObject17DispatchMenuEventEPNS_6StringEbbN4MMgc5GCAPI5GCRefINS_17InteractiveObjectEEENS5_INS_13DisplayObjectEEE(
    void *o, void *type, _Bool bubbles, _Bool cancelable, void *owner, void *target);
void _ZN10CorePlayer31SetCustomContextMenuMouseTargetEN4MMgc5GCAPI5GCRefIN7avmplus13DisplayObjectEEE(void *cp,
                                                                                                     void *t);
void *_ZN10CorePlayer31GetCustomContextMenuMouseTargetEv(void *cp);
void _ZN10CorePlayer13DoURLRequestsEb(void *cp, _Bool b);
uint32_t _ZNK7avmplus11ArrayObject9getLengthEv(void *a);
int _ZNK7avmplus11ArrayObject15getUintPropertyEj(void *a, uint32_t i);
// (ARM C++ ABI: constructors and destructors return this)
void *_ZN7avmplus12StUTF8StringC1EPNS_6StringE(void *st, void *s);
void *_ZN7avmplus12StUTF8StringD1Ev(void *st);
#define CP_AVMCORE 60  // CorePlayer: PlayerAvmCore*
#define CP_MENU_OWNER 1652  // CorePlayer: InteractiveObject* (InteractiveObject::_setContextMenuOwner)
#define K_MENU_ITEM_SELECT 40
#define K_MENU_SELECT 41
#define EV_TARGET 20  // EventObject: target
static void *cm_menu;  // the menu that asked to be shown, until air_ctxmenu_open reads it

static void *avmcore(void *cp) {
  return *(void **)((char *)cp + CP_AVMCORE);
}

// ContextMenuEvent.MENU_SELECT
static void menu_select(void *cp, void *menu, void *owner, void *target) {
  _ZN10CorePlayer31SetCustomContextMenuMouseTargetEN4MMgc5GCAPI5GCRefIN7avmplus13DisplayObjectEEE(cp, target);
  if (owner && target) {
    _ZN7avmplus21EventDispatcherObject17DispatchMenuEventEPNS_6StringEbbN4MMgc5GCAPI5GCRefINS_17InteractiveObjectEEENS5_INS_13DisplayObjectEEE(
        menu,
        (void *)(uintptr_t)_ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE(
            avmcore(cp), K_MENU_SELECT),
        0, 0, owner, target);
  }
}

// NativeMenu.dispatchContextMenuSelect(event)
static uintptr_t t_select(void *e, int32_t argc, uint32_t *argv) {
  void *cp = _ZNK7avmplus18PlayerScriptObject7splayerEv(THIS), *ev = (void *)argv[1];
  void *target = ev ? *(void **)((char *)ev + EV_TARGET) : NULL,
       *owner = *(void **)((char *)cp + CP_MENU_OWNER);
  menu_select(cp, THIS, owner, target);
  return UNDEF;
}

// ContextMenu.display(stage, x, y)
static uintptr_t t_display(void *e, int32_t argc, uint32_t *argv) {
  cm_menu = THIS;
  return UNDEF;
}

// ---- which menu, as Flash Player 32 chooses it (CorePlayer::DoContextMenu, FindCustomContextMenu,
// AddCustomMenuItemsAS2): the nearest object under the mouse with a menu, going up through its parents, then
// the main movie's own, even when nothing is under the mouse. In ActionScript 2 that is a clip's `menu`
// property, which AIR has no code for: it is found here, its onSelect(clip, menu) called, and its items read.
// In ActionScript 3 the event above finds it, except the main movie's when the mouse is over nothing.
// Stage.showMenu / showDefaultContextMenu false hides the built-in items (up to Print...) and keeps the
// movie's own. extif.c calls air_ctxmenu_open after a right press that opens a menu.
void *_ZN4MMgc6GCRootC1EPNS_2GCEPKvm(void *root, void *gc, const void *p, size_t n);
int _ZN10CorePlayer25GetWeakRefForScriptObjectEN4MMgc5GCAPI5GCRefI12ScriptObjectEE(void *cp, void *o);
_Bool _ZN10CorePlayer11GetVariableEN4MMgc5GCAPI5GCRefINS0_9GCWeakRefEEEPKcR10ScriptAtomjPNS2_I12ScriptObjectEE(
    void *cp, int weak, const char *name, int *out, uint32_t flags, void *o);
void *_ZN10CorePlayer8ToObjectERK10ScriptAtom(void *cp, const int *a);
_Bool _ZN10CorePlayer9ToBooleanERK10ScriptAtom(void *cp, const int *a);

typedef struct {
  char *s;
  int len, cap;
} FlashString;

void _ZN10CorePlayer13ToFlashStringERK10ScriptAtomR11FlashString(void *cp, const int *a, FlashString *s);
void _ZN11FlashString5ClearEv(FlashString *s);
void *_ZN10ScriptAtomC1Ev(int *a);
void *_ZN10ScriptAtomD1Ev(int *a);
int _ZNK10ScriptAtom7GetTypeEv(const int *a);
void *_ZNK10ScriptAtom15GetScriptObjectEv(const int *a);
void _ZN10ScriptAtom15SetScriptObjectEN4MMgc5GCAPI5GCRefI12ScriptObjectEE(int *a, void *o);
int _ZN12ScriptObject9GetLengthEv(void *o);
void _ZN12ScriptObject5GetAtEiR10ScriptAtom(void *o, int i, int *out);
void _ZN10CorePlayer14PushScriptAtomERK10ScriptAtom(void *cp, const int *a);
void _ZN10CorePlayer13PopAndDiscardEv(void *cp);
_Bool _ZN10CorePlayer14DoCallFunctionEN4MMgc5GCAPI5GCRefI12ScriptObjectEENS2_I12ScriptThreadEEPKcibS4_jNS_20DoCallFunctionOptionE(
    void *cp, void *self, void *thread, const char *name, int argc, _Bool b, void *fn, uint32_t flags,
    int opt);
void _ZN10CorePlayer9DoActionsEb(void *cp, _Bool b);
int _ZNK10CorePlayer21CalcCorePlayerVersionEv(void *cp);
char *_ZN11DisplayList7HitTestEP6SPOINT(void *dl, int *pt);
int _ZN11DisplayList9HitButtonEP6SPOINTb(void *dl, int *pt, _Bool b);
void *_ZN7SObject20GetInteractiveObjectEv(void *so);
void _ZN7avmplus17InteractiveObject20_setContextMenuOwnerEv(void *io);
extern char _ZTVN7avmplus17ContextMenuObjectE[];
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
  volatile int weak = _ZN10CorePlayer25GetWeakRefForScriptObjectEN4MMgc5GCAPI5GCRefI12ScriptObjectEE(cp, o);
  if (!weak ||
      !_ZN10CorePlayer11GetVariableEN4MMgc5GCAPI5GCRefINS0_9GCWeakRefEEEPKcR10ScriptAtomjPNS2_I12ScriptObjectEE(
          cp, weak, name, a, 0, NULL)) {
    return -1;
  }
  return _ZNK10ScriptAtom7GetTypeEv(a);
}

static void *get_obj(void *cp, void *o, const char *name) {
  int a;
  _ZN10ScriptAtomC1Ev(&a);
  void *r = get(cp, o, name, &a) == T_OBJECT ? _ZNK10ScriptAtom15GetScriptObjectEv(&a) : NULL;
  _ZN10ScriptAtomD1Ev(&a);
  return r;
}

static _Bool get_bool(void *cp, void *o, const char *name, _Bool none) {
  int a;
  _ZN10ScriptAtomC1Ev(&a);
  if (get(cp, o, name, &a) == T_BOOLEAN) {
    none = _ZN10CorePlayer9ToBooleanERK10ScriptAtom(cp, &a);
  }
  _ZN10ScriptAtomD1Ev(&a);
  return none;
}

static void *as2_object(void *so) {
  void *th = so ? AT(so, SO_THREAD) : NULL;
  return th ? AT(th, ST_OBJECT) : NULL;
}

static void *as2_menu(void *cp, void *obj) {
  int a;
  _ZN10ScriptAtomC1Ev(&a);
  void *r = obj && get(cp, obj, "menu", &a) >= 0 ? _ZN10CorePlayer8ToObjectERK10ScriptAtom(cp, &a) : NULL;
  _ZN10ScriptAtomD1Ev(&a);
  return r;
}

static void as2_call(void *cp, void *fn, void *second, void *first) {  // fn(first, second)
  int a;
  _ZN10ScriptAtomC1Ev(&a);
  _ZN10ScriptAtom15SetScriptObjectEN4MMgc5GCAPI5GCRefI12ScriptObjectEE(&a, second);
  _ZN10CorePlayer14PushScriptAtomERK10ScriptAtom(cp, &a);
  _ZN10ScriptAtom15SetScriptObjectEN4MMgc5GCAPI5GCRefI12ScriptObjectEE(&a, first);
  _ZN10CorePlayer14PushScriptAtomERK10ScriptAtom(cp, &a);
  _ZN10ScriptAtomD1Ev(&a);
  if (_ZN10CorePlayer14DoCallFunctionEN4MMgc5GCAPI5GCRefI12ScriptObjectEENS2_I12ScriptThreadEEPKcibS4_jNS_20DoCallFunctionOptionE(
          cp, NULL, NULL, "onSelect", 2, 0, fn, 0, 0)) {
    _ZN10CorePlayer9DoActionsEb(cp, 1);
  }
  _ZN10CorePlayer13PopAndDiscardEv(cp);
}

static void head(unsigned bits, void *cp, char *dl) {
  put('B');
  putn(dl[DL_MENU] ? bits : 0);
  put(' ');
  putn(_ZNK10CorePlayer21CalcCorePlayerVersionEv(cp));
  put('\n');
}

static void as2_items(void *cp, char *dl, void *m, void *clip) {
  // a GCRoot over as2, made once for the player's collector
  static void *rooted;
  static int root[32];
  void *gc = _ZN4MMgc2GC11GetActiveGCEv();
  if (rooted != gc) {
    rooted = gc;
    _ZN4MMgc6GCRootC1EPNS_2GCEPKvm(root, gc, &as2, sizeof as2);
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
  int n = 0, len = (v = get_obj(cp, menu, "customItems")) ? _ZN12ScriptObject9GetLengthEv(v) : 0;
  for (int i = 0; i < len && n < MAXI; i++) {
    int a;
    _ZN10ScriptAtomC1Ev(&a);
    _ZN12ScriptObject5GetAtEiR10ScriptAtom(v, i, &a);
    void *it = _ZNK10ScriptAtom7GetTypeEv(&a) == T_OBJECT ? _ZNK10ScriptAtom15GetScriptObjectEv(&a) : NULL;
    if (it) {
      as2.item[n] = it;
      if ((get(cp, it, "caption", &a) | 1) == 5 && (as2.fn[n] = get_obj(cp, it, "onSelect"))) {
        FlashString s = {0};
        _ZN10CorePlayer13ToFlashStringERK10ScriptAtomR11FlashString(cp, &a, &s);
        put_item(n++, get_bool(cp, it, "separatorBefore", 0), get_bool(cp, it, "enabled", 0),
                 get_bool(cp, it, "visible", 1), s.s, s.s ? s.len : 0);
        _ZN11FlashString5ClearEv(&s);
      }
    }
    _ZN10ScriptAtomD1Ev(&a);
  }
}

static void as3_items(void *cp, char *dl, void *m) {
  cm_shown = m;
  cm_shown_core = cp;
  head(air_ctxmenu_builtins(_ZN7avmplus17ContextMenuObject16get_builtInItemsEv(m)), cp, dl);
  void *arr = AT(m, CM_CUSTOM);
  uint32_t len = arr ? _ZNK7avmplus11ArrayObject9getLengthEv(arr) : 0;
  for (uint32_t i = 0; i < len && i < MAXI; i++) {
    int a = _ZNK7avmplus11ArrayObject15getUintPropertyEj(arr, i);
    if ((a & 7) != 1 || a == 1) {
      continue;
    }
    char *it = (char *)(uintptr_t)(a & ~7);
    if (!IS_CMI(it)) {
      continue;
    }
    void *cap = air_ctxmenu_caption(it);

    struct {
      char *p;
      int n;
    } st = {0};

    if (cap) {
      _ZN7avmplus12StUTF8StringC1EPNS_6StringE(&st, cap);
    }
    put_item(i, it[CMI_SEP], it[CMI_ENABLED], it[CMI_VISIBLE], st.p, st.n);
    if (cap) {
      _ZN7avmplus12StUTF8StringD1Ev(&st);
    }
  }
}

// target: what the contextMenu event went to (NULL when a listener cancelled it: then the movie's menu is as
// the event left it)
void air_ctxmenu_open(void *cp, char *dl, int x, int y, void *target) {
  cm_n = 0;
  cm_open = 1;
  as2_cp = NULL;
  as2.clip = NULL;
  cm_shown = NULL;
  for (int i = 0; i < MAXI; i++) {
    as2.item[i] = as2.fn[i] = NULL;
  }
  char *splayer = AT(cp, CP_SPLAYER), *root = splayer ? AT(splayer, ST_SOBJECT) : NULL;
  int ver = _ZNK10CorePlayer21CalcCorePlayerVersionEv(cp);
  void *m = NULL, *clip = NULL;
  if (ver > 6) {
    int pt[2] = {x, y}, p2[2] = {x, y};
    char *hit = _ZN11DisplayList7HitTestEP6SPOINT(dl, pt);
    if (ver >= 10) {
      char *b = (char *)(uintptr_t)_ZN11DisplayList9HitButtonEP6SPOINTb(dl, p2, 1);
      if (b && (!hit || *(int *)(b + SO_DEPTH) > *(int *)(hit + SO_DEPTH))) {
        hit = b;
      }
    }
    if (hit && AT(hit, SO_CHAR) && *(int *)(AT(hit, SO_CHAR) + CH_TYPE) == 14) {
      hit = AT(hit, SO_PARENT);
    }
    if (!hit || !AT(hit, SO_THREAD)) {
      hit = (char *)(uintptr_t)_ZN11DisplayList9HitButtonEP6SPOINTb(dl, p2, 1);
    }
    _Bool any = hit != NULL;
    for (; hit && !m; hit = AT(hit, SO_PARENT)) {
      // ActionScript 3's is nearer
      if (cm_menu && _ZN7SObject20GetInteractiveObjectEv(hit) == *(void **)((char *)cp + CP_MENU_OWNER)) {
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
    char *io = !cm_menu && target && root ? _ZN7SObject20GetInteractiveObjectEv(root) : NULL;
    for (int i = 0; io && i < 6; i++) {
      char *q = AT(io, IO_SLOTS + 4 * i);
      if (!q || *(char **)q != _ZTVN7avmplus17ContextMenuObjectE + 8) {
        continue;
      }
      _ZN7avmplus17InteractiveObject20_setContextMenuOwnerEv(io);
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
// The page (src/player/host/menu.ts) applies the caption rules.
const char *air_ctxmenu_items(void) {
  int o = cm_open;
  cm_open = 0;
  return o ? cm_text : NULL;
}

// run custom item <index> of the menu last read (MenuItemEventManagerAS2's and AS3's DispatchSelectEvent)
int air_ctxmenu_select_item(int index) {
  if (as2_cp) {
    if (index < 0 || index >= MAXI || !as2.fn[index]) {
      return 0;
    }
    as2_call(as2_cp, as2.fn[index], as2.item[index], as2.clip);
    _ZN10CorePlayer13DoURLRequestsEb(as2_cp, 0);
    return 1;
  }
  void *m = cm_shown, *cp = cm_shown_core;
  if (!m || !cp) {
    return 0;
  }
  void *arr = *(void **)((char *)m + CM_CUSTOM);
  if (!arr || index < 0 || (uint32_t)index >= _ZNK7avmplus11ArrayObject9getLengthEv(arr)) {
    return 0;
  }
  int a = _ZNK7avmplus11ArrayObject15getUintPropertyEj(arr, index);
  if ((a & 7) != 1 || a == 1) {
    return 0;
  }
  char *it = (char *)(uintptr_t)(a & ~7);
  if (!IS_CMI(it) || !it[CMI_ENABLED]) {
    return 0;
  }
  void *owner = *(void **)((char *)cp + CP_MENU_OWNER),
       *target = _ZN10CorePlayer31GetCustomContextMenuMouseTargetEv(cp);
  if (!owner || !target) {
    return 0;
  }
  _ZN7avmplus21EventDispatcherObject17DispatchMenuEventEPNS_6StringEbbN4MMgc5GCAPI5GCRefINS_17InteractiveObjectEEENS5_INS_13DisplayObjectEEE(
      it,
      (void *)(uintptr_t)_ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE(
          avmcore(cp), K_MENU_ITEM_SELECT),
      0, 0, owner, target);
  _ZN10CorePlayer13DoURLRequestsEb(cp, 0);
  return 1;
}

// flash.media.AudioDeviceManager.getInstance(), which AIR for iOS answers with null (airstubs.py keeps the
// one object)
void *_ZN7avmplus23AudioDeviceManagerClass18createInstanceProcEPNS_12ClassClosureE(void *cls);

static uintptr_t t_adm(void *e, int32_t argc, uint32_t *argv) {
  return (uintptr_t)_ZN7avmplus23AudioDeviceManagerClass18createInstanceProcEPNS_12ClassClosureE(THIS);
}

const GprMethodProc air_cm_thunks[38] = {
    t_bi_get,   t_bi_set,  t_ci_get,  t_ci_set,  t_hide,    t_cap_get, t_cap_set, t_sep_get,
    t_sep_set,  t_vis_get, t_vis_set, t_en_get,  t_en_set,  t_b0_get,  t_b0_set,  t_b1_get,
    t_b1_set,   t_b2_get,  t_b2_set,  t_b3_get,  t_b3_set,  t_b4_get,  t_b4_set,  t_b5_get,
    t_b5_set,   t_b6_get,  t_b6_set,  t_b7_get,  t_b7_set,  t_select,  t_display, t_link_get,
    t_link_set, t_cbm_get, t_cbm_set, t_cbi_get, t_cbi_set, t_adm};

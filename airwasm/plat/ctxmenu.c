// flash.ui.ContextMenu, ContextMenuItem and ContextMenuBuiltInItems: AIR for iOS ships these AS3 classes as stubs
// (isSupported false, every property null), though the C++ ContextMenuObject and ContextMenuItemObject are compiled in.
// tools/air/lcabc.py makes their properties native in its copy of avmglue's ABC and gives the two constructors real
// bodies; these thunks bind the properties (lconn.c's air_fillInMethods registers them). Field offsets are AIR's
// armv7 layout. The built-in item switches (save, zoom, quality, ...) have no field in AIR's object: they are kept
// here, per object, and web/ctxmenu (via air_ctxmenu_*) reads them when the menu opens.
#include <stdint.h>
#include <stddef.h>

typedef uintptr_t (*GprMethodProc)(void *env, int32_t argc, uint32_t *argv);
extern const int air_cm_ids[38];   // generated (lcabc.py), in the order of thunks[] below

void *_ZN7avmplus17ContextMenuObject16get_builtInItemsEv(void *o);
void _ZN4MMgc2GC14WriteBarrierRCEPKvS2_(void *address, const void *value);
void *_ZN4MMgc2GC11GetActiveGCEv(void);
void _ZN7avmplus7AvmCore16atomWriteBarrierEPN4MMgc2GCEPKvPii(void *gc, const void *container, int *address, int atom);

#define UNDEF 4
#define THIS ((char *)argv[0])
// (the C++ set_builtInItems also calls method 35 of the class, which in this ABC is hideBuiltInItems)
#define CM_BUILTIN 60    // ContextMenuObject: GCMember<ContextMenuBuiltInItemsObject> builtInItems
#define CM_CUSTOM 64     // ContextMenuObject: GCMember<ArrayObject> customItems
#define CM_LINK 68       //                    GCMember<URLRequestObject> link
#define CM_CBMENU 72     //                    bool clipboardMenu
#define CM_CBITEMS 76    //                    GCMember<ContextMenuClipboardItemsObject> clipboardItems
#define CMI_SEP 64       // ContextMenuItemObject: bool separatorBefore
#define CMI_VISIBLE 65   //                        bool visible
#define CMI_ENABLED 66   //                        (padding: enabled, kept here)
// The caption and enabled flag live in AIR's platform menu item (CTMenuItem), whose iOS methods keep nothing, so the
// caption goes in MenuItemObject's data atom (NativeMenuItem.data, a stub in AIR's ABC) and enabled in padding.
#define MI_DATA 52       // MenuItemObject: AtomWB data

// built-in item switches, per ContextMenuBuiltInItems object (bit i = item i of save zoom quality play loop rewind
// forwardAndBack print): a small table, the oldest entry giving way when it is full
#define NB 512
static struct { void *o; unsigned char bits; } bi[NB]; static int bi_next;
static int bi_find(void *o, int make) {
  for (int i = 0; i < NB; i++) if (bi[i].o == o) return i;
  if (!make) return -1;
  int i = bi_next++ % NB; bi[i].o = o; bi[i].bits = 0xff; return i;
}
unsigned air_ctxmenu_builtins(void *o) { int i = o ? bi_find(o, 0) : -1; return i < 0 ? 0xff : bi[i].bits; }   // for the menu

static uintptr_t t_bi_get(void *e, int32_t argc, uint32_t *argv) { return (uintptr_t)_ZN7avmplus17ContextMenuObject16get_builtInItemsEv(THIS); }
static uintptr_t t_bi_set(void *e, int32_t argc, uint32_t *argv) { _ZN4MMgc2GC14WriteBarrierRCEPKvS2_(THIS + CM_BUILTIN, (void *)argv[1]); return UNDEF; }
static uintptr_t t_ci_get(void *e, int32_t argc, uint32_t *argv) { return *(uintptr_t *)(THIS + CM_CUSTOM); }
static uintptr_t t_ci_set(void *e, int32_t argc, uint32_t *argv) { _ZN4MMgc2GC14WriteBarrierRCEPKvS2_(THIS + CM_CUSTOM, (void *)argv[1]); return UNDEF; }
#define REF(name, off) \
  static uintptr_t t_##name##_get(void *e, int32_t argc, uint32_t *argv) { return *(uintptr_t *)(THIS + off); } \
  static uintptr_t t_##name##_set(void *e, int32_t argc, uint32_t *argv) { _ZN4MMgc2GC14WriteBarrierRCEPKvS2_(THIS + off, (void *)argv[1]); return UNDEF; }
REF(link, CM_LINK) REF(cbi, CM_CBITEMS)
static uintptr_t t_cbm_get(void *e, int32_t argc, uint32_t *argv) { return *(unsigned char *)(THIS + CM_CBMENU); }
static uintptr_t t_cbm_set(void *e, int32_t argc, uint32_t *argv) { *(unsigned char *)(THIS + CM_CBMENU) = argv[1] != 0; return UNDEF; }
static uintptr_t t_hide(void *e, int32_t argc, uint32_t *argv) {   // Flash Player keeps only Settings and About
  void *b = _ZN7avmplus17ContextMenuObject16get_builtInItemsEv(THIS);
  if (b) bi[bi_find(b, 1)].bits = 0;
  return UNDEF;
}
static uintptr_t t_cap_get(void *e, int32_t argc, uint32_t *argv) { int a = *(int *)(THIS + MI_DATA); return (a & 7) == 2 ? (uintptr_t)(a & ~7) : 0; }
static uintptr_t t_cap_set(void *e, int32_t argc, uint32_t *argv) {
  int a = argv[1] ? (int)(argv[1] | 2) : 1;   // String atom (kStringType 2), or null (kObjectType 1 with no pointer)
  _ZN7avmplus7AvmCore16atomWriteBarrierEPN4MMgc2GCEPKvPii(_ZN4MMgc2GC11GetActiveGCEv(), THIS, (int *)(THIS + MI_DATA), a);
  return UNDEF;
}
void *air_ctxmenu_caption(void *item) { int a = *(int *)((char *)item + MI_DATA); return (a & 7) == 2 ? (void *)(uintptr_t)(a & ~7) : 0; }
static uintptr_t t_sep_get(void *e, int32_t argc, uint32_t *argv) { return *(unsigned char *)(THIS + CMI_SEP); }
static uintptr_t t_sep_set(void *e, int32_t argc, uint32_t *argv) { *(unsigned char *)(THIS + CMI_SEP) = argv[1] != 0; return UNDEF; }
static uintptr_t t_vis_get(void *e, int32_t argc, uint32_t *argv) { return *(unsigned char *)(THIS + CMI_VISIBLE); }
static uintptr_t t_vis_set(void *e, int32_t argc, uint32_t *argv) { *(unsigned char *)(THIS + CMI_VISIBLE) = argv[1] != 0; return UNDEF; }
// (enabled is NativeMenuItem's: only a ContextMenuItemObject has the padding byte, so any other menu item answers true)
extern char _ZTVN7avmplus21ContextMenuItemObjectE[];
#define IS_CMI(p) (*(char **)(p) == _ZTVN7avmplus21ContextMenuItemObjectE + 8)
static uintptr_t t_en_get(void *e, int32_t argc, uint32_t *argv) { return IS_CMI(THIS) ? *(unsigned char *)(THIS + CMI_ENABLED) : 1; }
static uintptr_t t_en_set(void *e, int32_t argc, uint32_t *argv) { if (IS_CMI(THIS)) *(unsigned char *)(THIS + CMI_ENABLED) = argv[1] != 0; return UNDEF; }
#define BIT(n) \
  static uintptr_t t_b##n##_get(void *e, int32_t argc, uint32_t *argv) { return (air_ctxmenu_builtins(THIS) >> n) & 1; } \
  static uintptr_t t_b##n##_set(void *e, int32_t argc, uint32_t *argv) { int i = bi_find(THIS, 1); if (argv[1]) bi[i].bits |= 1 << n; else bi[i].bits &= ~(1 << n); return UNDEF; }
BIT(0) BIT(1) BIT(2) BIT(3) BIT(4) BIT(5) BIT(6) BIT(7)


// ---- the menu: on a right-click AIR's View dispatches MouseEvent.CONTEXT_MENU (unless the movie listens for
// rightMouseDown); InteractiveObject.onContextMenuEvent, on the nearest object with a contextMenu, sets itself as the
// menu's owner (CorePlayer+1652), then calls menu.dispatchContextMenuSelect(e) and menu.display(stage, x, y), which
// land here. The page (web/air.js) then asks air_ctxmenu_items() for what to show, and air_ctxmenu_pick() runs an item.
void *_ZNK7avmplus18PlayerScriptObject7splayerEv(void *o);
int _ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE(void *core, int c);
_Bool _ZN7avmplus21EventDispatcherObject17DispatchMenuEventEPNS_6StringEbbN4MMgc5GCAPI5GCRefINS_17InteractiveObjectEEENS5_INS_13DisplayObjectEEE(
  void *o, void *type, _Bool bubbles, _Bool cancelable, void *owner, void *target);
void _ZN10CorePlayer31SetCustomContextMenuMouseTargetEN4MMgc5GCAPI5GCRefIN7avmplus13DisplayObjectEEE(void *cp, void *t);
void *_ZN10CorePlayer31GetCustomContextMenuMouseTargetEv(void *cp);
void _ZN10CorePlayer13DoURLRequestsEb(void *cp, _Bool b);
uint32_t _ZNK7avmplus11ArrayObject9getLengthEv(void *a);
int _ZNK7avmplus11ArrayObject15getUintPropertyEj(void *a, uint32_t i);
void *_ZN7avmplus12StUTF8StringC1EPNS_6StringE(void *st, void *s);   // (ARM C++ ABI: constructors and destructors return this)
void *_ZN7avmplus12StUTF8StringD1Ev(void *st);
#define CP_AVMCORE 60      // CorePlayer: PlayerAvmCore*
#define CP_MENU_OWNER 1652 // CorePlayer: InteractiveObject* (InteractiveObject::_setContextMenuOwner)
#define K_MENU_ITEM_SELECT 40
#define K_MENU_SELECT 41
#define EV_TARGET 20       // EventObject: target
static void *cm_menu, *cm_core;   // the menu that asked to be shown, for the page to read; cleared once read
static int cm_x, cm_y;
static void *avmcore(void *cp) { return *(void **)((char *)cp + CP_AVMCORE); }
static uintptr_t t_select(void *e, int32_t argc, uint32_t *argv) {   // NativeMenu.dispatchContextMenuSelect(event)
  void *cp = _ZNK7avmplus18PlayerScriptObject7splayerEv(THIS), *ev = (void *)argv[1];
  void *target = ev ? *(void **)((char *)ev + EV_TARGET) : NULL, *owner = *(void **)((char *)cp + CP_MENU_OWNER);
  _ZN10CorePlayer31SetCustomContextMenuMouseTargetEN4MMgc5GCAPI5GCRefIN7avmplus13DisplayObjectEEE(cp, target);
  if (owner && target)
    _ZN7avmplus21EventDispatcherObject17DispatchMenuEventEPNS_6StringEbbN4MMgc5GCAPI5GCRefINS_17InteractiveObjectEEENS5_INS_13DisplayObjectEEE(
      THIS, (void *)(uintptr_t)_ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE(avmcore(cp), K_MENU_SELECT), 0, 0, owner, target);
  return UNDEF;
}
static uintptr_t t_display(void *e, int32_t argc, uint32_t *argv) {   // ContextMenu.display(stage, x, y)
  cm_menu = THIS; cm_core = _ZNK7avmplus18PlayerScriptObject7splayerEv(THIS);
  return UNDEF;
}
// the pending menu as text for the page: "B<builtin bits>\n" then "<index>\t<flags>\t<caption>\n" per custom item,
// flags bit 0 separatorBefore, bit 1 enabled, bit 2 visible. NULL when no menu asked to be shown since the last call.
static char cm_text[8192];
static void *cm_shown, *cm_shown_core;
const char *air_ctxmenu_items(void) {
  void *m = cm_menu; cm_menu = NULL;
  if (!m) return NULL;
  cm_shown = m; cm_shown_core = cm_core;
  int n = 0;
  #define PUT(c) do { if (n < (int)sizeof cm_text - 1) cm_text[n++] = (c); } while (0)
  unsigned bits = air_ctxmenu_builtins(_ZN7avmplus17ContextMenuObject16get_builtInItemsEv(m));
  PUT('B'); for (int d = 100; d; d /= 10) if (bits >= (unsigned)d || d == 1) PUT('0' + bits / d % 10); PUT('\n');
  void *arr = *(void **)((char *)m + CM_CUSTOM);
  uint32_t len = arr ? _ZNK7avmplus11ArrayObject9getLengthEv(arr) : 0;
  for (uint32_t i = 0; i < len && i < 64; i++) {
    int a = _ZNK7avmplus11ArrayObject15getUintPropertyEj(arr, i);
    if ((a & 7) != 1 || a == 1) continue;
    char *it = (char *)(uintptr_t)(a & ~7);
    if (!IS_CMI(it)) continue;
    void *cap = air_ctxmenu_caption(it);
    if (i >= 10) PUT('0' + i / 10); PUT('0' + i % 10); PUT('\t');
    PUT('0' + ((it[CMI_SEP] ? 1 : 0) | (it[CMI_ENABLED] ? 2 : 0) | (it[CMI_VISIBLE] ? 4 : 0))); PUT('\t');
    if (cap) {
      struct { char *p; int n; } st;
      _ZN7avmplus12StUTF8StringC1EPNS_6StringE(&st, cap);
      for (int k = 0; k < st.n; k++) PUT(st.p[k] == '\n' || st.p[k] == '\t' ? ' ' : st.p[k]);
      _ZN7avmplus12StUTF8StringD1Ev(&st);
    }
    PUT('\n');
  }
  cm_text[n] = 0;
  return cm_text;
}
// run custom item <index> of the menu last read (MenuItemEventManagerAS3::DispatchSelectEvent's steps)
int air_ctxmenu_select_item(int index) {
  void *m = cm_shown, *cp = cm_shown_core;
  if (!m || !cp) return 0;
  void *arr = *(void **)((char *)m + CM_CUSTOM);
  if (!arr || index < 0 || (uint32_t)index >= _ZNK7avmplus11ArrayObject9getLengthEv(arr)) return 0;
  int a = _ZNK7avmplus11ArrayObject15getUintPropertyEj(arr, index);
  if ((a & 7) != 1 || a == 1) return 0;
  char *it = (char *)(uintptr_t)(a & ~7);
  if (!IS_CMI(it) || !it[CMI_ENABLED]) return 0;
  void *owner = *(void **)((char *)cp + CP_MENU_OWNER), *target = _ZN10CorePlayer31GetCustomContextMenuMouseTargetEv(cp);
  if (!owner || !target) return 0;
  _ZN7avmplus21EventDispatcherObject17DispatchMenuEventEPNS_6StringEbbN4MMgc5GCAPI5GCRefINS_17InteractiveObjectEEENS5_INS_13DisplayObjectEEE(
    it, (void *)(uintptr_t)_ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE(avmcore(cp), K_MENU_ITEM_SELECT), 0, 0, owner, target);
  _ZN10CorePlayer13DoURLRequestsEb(cp, 0);
  return 1;
}

// flash.media.AudioDeviceManager.getInstance(), which AIR for iOS answers with null (airstubs.py keeps the one object)
void *_ZN7avmplus23AudioDeviceManagerClass18createInstanceProcEPNS_12ClassClosureE(void *cls);
static uintptr_t t_adm(void *e, int32_t argc, uint32_t *argv) { return (uintptr_t)_ZN7avmplus23AudioDeviceManagerClass18createInstanceProcEPNS_12ClassClosureE(THIS); }
const GprMethodProc air_cm_thunks[38] = {
  t_bi_get, t_bi_set, t_ci_get, t_ci_set, t_hide, t_cap_get, t_cap_set, t_sep_get, t_sep_set, t_vis_get, t_vis_set, t_en_get, t_en_set,
  t_b0_get, t_b0_set, t_b1_get, t_b1_set, t_b2_get, t_b2_set, t_b3_get, t_b3_set, t_b4_get, t_b4_set, t_b5_get, t_b5_set,
  t_b6_get, t_b6_set, t_b7_get, t_b7_set, t_select, t_display,
  t_link_get, t_link_set, t_cbm_get, t_cbm_set, t_cbi_get, t_cbi_set, t_adm };

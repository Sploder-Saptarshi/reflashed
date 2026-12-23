// flash.ui.ContextMenu, ContextMenuItem and ContextMenuBuiltInItems: AIR for iOS ships these AS3 classes as
// stubs (isSupported false, every property null), though the C++ ContextMenuObject and ContextMenuItemObject
// are compiled in. native/as3-api/patch_avmglue.py makes their properties native in its copy of avmglue's ABC
// and gives the two constructors real bodies; these thunks bind the properties (local_connection.c's
// reflashed_fillInMethods registers them). Field offsets are AIR's armv7 layout. The built-in item switches
// (save, zoom, quality,
// ...) have no field in AIR's object: they are kept here, per object, and src/player/host/page/menu.ts (via
// reflashed_ctxmenu_*) reads them when the menu opens.
#include "context_menu.h"

typedef uintptr_t (*GprMethodProc)(void *env, int32_t argc, uint32_t *argv);
extern const int reflashed_cm_ids[38];  // generated (patch_avmglue.py), in the order of thunks[] below

void GC_WriteBarrierRC(void *address, const void *value);
void AvmCore_atomWriteBarrier(void *gc, const void *container, int *address, int atom);

#define UNDEF 4
#define THIS ((char *)argv[0])
// (the C++ set_builtInItems also calls method 35 of the class, which in this ABC is hideBuiltInItems)
#define CM_BUILTIN 60  // ContextMenuObject: GCMember<ContextMenuBuiltInItemsObject> builtInItems
#define CM_LINK 68  //                    GCMember<URLRequestObject> link
#define CM_CBMENU 72  //                    bool clipboardMenu
#define CM_CBITEMS 76  //                    GCMember<ContextMenuClipboardItemsObject> clipboardItems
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

unsigned reflashed_ctxmenu_builtins(void *o) {
  int i = o ? bi_find(o, 0) : -1;
  return i < 0 ? 0xff : bi[i].bits;
}

static uintptr_t t_bi_get(void *e, int32_t argc, uint32_t *argv) {
  return (uintptr_t)ContextMenuObject_get_builtInItems(THIS);
}

static uintptr_t t_bi_set(void *e, int32_t argc, uint32_t *argv) {
  GC_WriteBarrierRC(THIS + CM_BUILTIN, (void *)argv[1]);
  return UNDEF;
}

static uintptr_t t_ci_get(void *e, int32_t argc, uint32_t *argv) {
  return *(uintptr_t *)(THIS + CM_CUSTOM);
}

static uintptr_t t_ci_set(void *e, int32_t argc, uint32_t *argv) {
  GC_WriteBarrierRC(THIS + CM_CUSTOM, (void *)argv[1]);
  return UNDEF;
}

#define REF(name, off)                                                     \
  static uintptr_t t_##name##_get(void *e, int32_t argc, uint32_t *argv) { \
    return *(uintptr_t *)(THIS + off);                                     \
  }                                                                        \
  static uintptr_t t_##name##_set(void *e, int32_t argc, uint32_t *argv) { \
    GC_WriteBarrierRC(THIS + off, (void *)argv[1]);                        \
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
  void *b = ContextMenuObject_get_builtInItems(THIS);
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
  AvmCore_atomWriteBarrier(GC_GetActiveGC(), THIS, (int *)(THIS + MI_DATA), a);
  return UNDEF;
}

void *reflashed_ctxmenu_caption(void *item) {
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

// enabled is NativeMenuItem's: only a ContextMenuItemObject has the padding byte, so any other menu item
// answers true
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
    return (reflashed_ctxmenu_builtins(THIS) >> n) & 1;                  \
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
BIT(2)
BIT(3)
BIT(4)
BIT(5)
BIT(6)
BIT(7)
#undef BIT

// NativeMenu.dispatchContextMenuSelect(event)
static uintptr_t t_select(void *e, int32_t argc, uint32_t *argv) {
  reflashed_ctxmenu_dispatch_select(THIS, (void *)argv[1]);
  return UNDEF;
}

// ContextMenu.display(stage, x, y)
static uintptr_t t_display(void *e, int32_t argc, uint32_t *argv) {
  reflashed_ctxmenu_display(THIS);
  return UNDEF;
}

// flash.media.AudioDeviceManager.getInstance(), which AIR for iOS answers with null (class_bodies.py keeps
// the one object)
void *AudioDeviceManagerClass_createInstanceProc(void *cls);

static uintptr_t t_adm(void *e, int32_t argc, uint32_t *argv) {
  return (uintptr_t)AudioDeviceManagerClass_createInstanceProc(THIS);
}

const GprMethodProc reflashed_cm_thunks[38] = {
    t_bi_get,   t_bi_set,  t_ci_get,  t_ci_set,  t_hide,    t_cap_get, t_cap_set, t_sep_get,
    t_sep_set,  t_vis_get, t_vis_set, t_en_get,  t_en_set,  t_b0_get,  t_b0_set,  t_b1_get,
    t_b1_set,   t_b2_get,  t_b2_set,  t_b3_get,  t_b3_set,  t_b4_get,  t_b4_set,  t_b5_get,
    t_b5_set,   t_b6_get,  t_b6_set,  t_b7_get,  t_b7_set,  t_select,  t_display, t_link_get,
    t_link_set, t_cbm_get, t_cbm_set, t_cbi_get, t_cbi_set, t_adm};

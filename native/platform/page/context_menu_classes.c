// flash.ui.ContextMenu, ContextMenuItem and ContextMenuBuiltInItems: AIR for iOS ships these AS3 classes as
// stubs (isSupported false, every property null), though the C++ ContextMenuObject and ContextMenuItemObject
// are compiled in. native/as3-api/patch_avmglue.py makes their properties native in its copy of avmglue's ABC
// and gives the two constructors real bodies; native_methods.c binds the functions of this file to them.
// Field offsets are AIR's armv7 layout. The built-in item switches (save, zoom, quality, ...) have no field
// in AIR's object: they are kept here, per object, until context_menu.c reads them when the menu opens.
#include "context_menu.h"
#include "../script/native_methods.h"

void GC_WriteBarrierRC(void *address, const void *value);
void AvmCore_atomWriteBarrier(void *gc, const void *container, int *address, int atom);
// flash.media.AudioDeviceManager.getInstance(), which AIR for iOS answers with null (class_bodies.py keeps
// the one object)
void *AudioDeviceManagerClass_createInstanceProc(void *cls);

// ContextMenuObject
// (its C++ set_builtInItems also calls method 35 of the class, which in this ABC is hideBuiltInItems)
#define MENU_BUILT_IN_ITEMS 60  // GCMember<ContextMenuBuiltInItemsObject>
#define MENU_LINK 68  // GCMember<URLRequestObject>
#define MENU_CLIPBOARD_MENU 72  // bool
#define MENU_CLIPBOARD_ITEMS 76  // GCMember<ContextMenuClipboardItemsObject>
// MenuItemObject: AtomWB data. The caption and enabled flag live in AIR's platform menu item (CTMenuItem),
// whose iOS methods keep nothing, so the caption goes in NativeMenuItem.data, a stub in AIR's ABC, and
// enabled in padding
#define ITEM_DATA 52

// Atoms: a pointer with its kind in the lowest three bits
enum { KIND_MASK = 7, STRING_KIND = 2, NULL_ATOM = 1 };

// ---- the built-in items' switches: the objects that changed any, the oldest giving way when the table is
// full

enum { MAX_CHANGED = 512 };

static struct {
  void *object;
  unsigned char bits;
} changed[MAX_CHANGED];

static unsigned char *find_switches(void *built_in_items) {
  for (int i = 0; i < MAX_CHANGED; i++) {
    if (changed[i].object == built_in_items) {
      return &changed[i].bits;
    }
  }
  return NULL;
}

static unsigned char *switches_of(void *built_in_items) {
  static int next;
  unsigned char *switches = find_switches(built_in_items);
  if (!switches) {
    int i = next++ % MAX_CHANGED;
    changed[i].object = built_in_items;
    changed[i].bits = ALL_BUILT_IN_ITEMS;
    switches = &changed[i].bits;
  }
  return switches;
}

unsigned reflashed_ctxmenu_builtins(void *built_in_items) {
  unsigned char *switches = built_in_items ? find_switches(built_in_items) : NULL;
  return switches ? *switches : ALL_BUILT_IN_ITEMS;
}

// ---- the properties

#define GETTER(name) static uintptr_t get_##name(void *env, int32_t argc, uint32_t *argv)
#define SETTER(name) static uintptr_t set_##name(void *env, int32_t argc, uint32_t *argv)

#define OBJECT_PROPERTY(name, offset)                  \
  GETTER(name) {                                       \
    return *(uintptr_t *)(THIS + offset);              \
  }                                                    \
  SETTER(name) {                                       \
    GC_WriteBarrierRC(THIS + offset, (void *)argv[1]); \
    return UNDEFINED_ATOM;                             \
  }

#define BOOLEAN_PROPERTY(name, offset)                \
  GETTER(name) {                                      \
    return *(unsigned char *)(THIS + offset);         \
  }                                                   \
  SETTER(name) {                                      \
    *(unsigned char *)(THIS + offset) = argv[1] != 0; \
    return UNDEFINED_ATOM;                            \
  }

#define BUILT_IN_PROPERTY(name, bit)                                      \
  GETTER(name) {                                                          \
    return (reflashed_ctxmenu_builtins(THIS) >> bit) & 1;                 \
  }                                                                       \
  SETTER(name) {                                                          \
    unsigned char *switches = switches_of(THIS);                          \
    *switches = argv[1] ? *switches | 1 << bit : *switches & ~(1 << bit); \
    return UNDEFINED_ATOM;                                                \
  }

// clang-format off
OBJECT_PROPERTY(custom_items, MENU_CUSTOM_ITEMS)
OBJECT_PROPERTY(link, MENU_LINK)
OBJECT_PROPERTY(clipboard_items, MENU_CLIPBOARD_ITEMS)
BOOLEAN_PROPERTY(clipboard_menu, MENU_CLIPBOARD_MENU)
BOOLEAN_PROPERTY(separator_before, ITEM_SEPARATOR_BEFORE)
BOOLEAN_PROPERTY(visible, ITEM_VISIBLE)
BUILT_IN_PROPERTY(save, 0)
BUILT_IN_PROPERTY(zoom, 1)
BUILT_IN_PROPERTY(quality, 2)
BUILT_IN_PROPERTY(play, 3)
BUILT_IN_PROPERTY(loop, 4)
BUILT_IN_PROPERTY(rewind, 5)
BUILT_IN_PROPERTY(forward_and_back, 6)
BUILT_IN_PROPERTY(print, 7)
// clang-format on

GETTER(built_in_items) {
  return (uintptr_t)ContextMenuObject_get_builtInItems(THIS);
}

SETTER(built_in_items) {
  GC_WriteBarrierRC(THIS + MENU_BUILT_IN_ITEMS, (void *)argv[1]);
  return UNDEFINED_ATOM;
}

void *reflashed_ctxmenu_caption(void *item) {
  int atom = *(int *)((char *)item + ITEM_DATA);
  return (atom & KIND_MASK) == STRING_KIND ? (void *)(uintptr_t)(atom & ~KIND_MASK) : NULL;
}

GETTER(caption) {
  return (uintptr_t)reflashed_ctxmenu_caption(THIS);
}

SETTER(caption) {
  int atom = argv[1] ? (int)(argv[1] | STRING_KIND) : NULL_ATOM;
  AvmCore_atomWriteBarrier(GC_GetActiveGC(), THIS, (int *)(THIS + ITEM_DATA), atom);
  return UNDEFINED_ATOM;
}

// NativeMenuItem's: only a ContextMenuItem has the padding byte, so any other menu item answers true
GETTER(enabled) {
  return IS_CONTEXT_MENU_ITEM(THIS) ? *(unsigned char *)(THIS + ITEM_ENABLED) : 1;
}

SETTER(enabled) {
  if (IS_CONTEXT_MENU_ITEM(THIS)) {
    *(unsigned char *)(THIS + ITEM_ENABLED) = argv[1] != 0;
  }
  return UNDEFINED_ATOM;
}

// ---- the methods

// Flash Player keeps only Settings and About
static uintptr_t hide_built_in_items(void *env, int32_t argc, uint32_t *argv) {
  void *built_in_items = ContextMenuObject_get_builtInItems(THIS);
  if (built_in_items) {
    *switches_of(built_in_items) = 0;
  }
  return UNDEFINED_ATOM;
}

// NativeMenu.dispatchContextMenuSelect(event)
static uintptr_t dispatch_select(void *env, int32_t argc, uint32_t *argv) {
  reflashed_ctxmenu_dispatch_select(THIS, (void *)argv[1]);
  return UNDEFINED_ATOM;
}

// ContextMenu.display(stage, x, y)
static uintptr_t display(void *env, int32_t argc, uint32_t *argv) {
  reflashed_ctxmenu_display(THIS);
  return UNDEFINED_ATOM;
}

static uintptr_t audio_device_manager(void *env, int32_t argc, uint32_t *argv) {
  return (uintptr_t)AudioDeviceManagerClass_createInstanceProc(THIS);
}

#define BOTH(name) get_##name, set_##name

// in the order of CONTEXT_MENU in patch_avmglue.py
// clang-format off
const NativeFunction reflashed_context_menu_functions[CONTEXT_MENU_METHODS] = {
    BOTH(built_in_items),
    BOTH(custom_items),
    hide_built_in_items,
    BOTH(caption),
    BOTH(separator_before),
    BOTH(visible),
    BOTH(enabled),
    BOTH(save),
    BOTH(zoom),
    BOTH(quality),
    BOTH(play),
    BOTH(loop),
    BOTH(rewind),
    BOTH(forward_and_back),
    BOTH(print),
    dispatch_select,
    display,
    BOTH(link),
    BOTH(clipboard_menu),
    BOTH(clipboard_items),
    audio_device_manager,
};
// clang-format on

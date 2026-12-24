// The movie's context menu: what the files that choose, describe and run it know of each other.
//   context_menu.c           which menu a right-click opens; ActionScript 3's items
//   context_menu_as2.c       ActionScript 2's: a clip's `menu` property
//   context_menu_text.c      the menu as text for the page
//   context_menu_classes.c   the ActionScript 3 classes ContextMenu, ContextMenuItem, ContextMenuBuiltInItems
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "../../air-names.h"

// A pointer field of one of the player's objects
#define POINTER_AT(object, offset) (*(char **)((char *)(object) + (offset)))

#define SOBJECT_THREAD 144  // SObject: its ScriptThread
// ContextMenuObject: GCMember<ArrayObject> customItems
#define MENU_CUSTOM_ITEMS 64
// ContextMenuItemObject: two bools of its own, and enabled, which we keep in the padding after them
#define ITEM_SEPARATOR_BEFORE 64
#define ITEM_VISIBLE 65
#define ITEM_ENABLED 66

extern char ContextMenuItemObject_vtable[];
#define IS_CONTEXT_MENU_ITEM(object) (*(char **)(object) == ContextMenuItemObject_vtable + 8)

enum { MAX_ITEMS = 64 };  // custom items that are read; the page shows at most 15

// The built-in items, a bit for each: save, zoom, quality, play, loop, rewind, forwardAndBack, print
enum { ALL_BUILT_IN_ITEMS = 0xff };

void *ContextMenuObject_get_builtInItems(void *menu);
void CorePlayer_DoURLRequests(void *player, _Bool flag);
int CorePlayer_CalcCorePlayerVersion(void *player);
void *GC_GetActiveGC(void);

// context_menu_classes.c
unsigned reflashed_ctxmenu_builtins(void *built_in_items);
void *reflashed_ctxmenu_caption(void *item);

// context_menu.c
void reflashed_ctxmenu_dispatch_select(void *menu, void *event);
void reflashed_ctxmenu_display(void *menu);

// context_menu_as2.c
void *reflashed_ctxmenu_as2_clip(void *sobject);  // its ActionScript 2 object, or NULL
void *reflashed_ctxmenu_as2_find(void *player, void *clip);  // clip.menu, or NULL
void reflashed_ctxmenu_as2_open(void *player, char *display_list, void *menu, void *clip);
void reflashed_ctxmenu_as2_forget(void);
_Bool reflashed_ctxmenu_as2_is_open(void);
_Bool reflashed_ctxmenu_as2_select(int index);

// context_menu_text.c
void reflashed_ctxmenu_text_start(void *player, char *display_list, unsigned built_in_items);
void reflashed_ctxmenu_text_item(int index, _Bool separator_before, _Bool enabled, _Bool visible,
                                 const char *caption, int length);

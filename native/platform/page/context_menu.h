// The movie's context menu: what context_menu.c, which chooses and runs it, and context_menu_classes.c, the
// ActionScript 3 classes, know of each other.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "../../air-names.h"

#define CM_CUSTOM 64  // ContextMenuObject: GCMember<ArrayObject> customItems
#define CMI_SEP 64  // ContextMenuItemObject: bool separatorBefore
#define CMI_VISIBLE 65  //                        bool visible
#define CMI_ENABLED 66  //                        (padding: enabled, kept here)

extern char ContextMenuItemObject_vtable[];
#define IS_CMI(p) (*(char **)(p) == ContextMenuItemObject_vtable + 8)

void *ContextMenuObject_get_builtInItems(void *menu);
void *GC_GetActiveGC(void);

// context_menu_classes.c
unsigned reflashed_ctxmenu_builtins(void *built_in_items);  // a bit for each that is on
void *reflashed_ctxmenu_caption(void *item);

// context_menu.c
void reflashed_ctxmenu_dispatch_select(void *menu, void *event);
void reflashed_ctxmenu_display(void *menu);

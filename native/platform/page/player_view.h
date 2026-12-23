/* The stage's coreplayer::View, for code of ours that runs inside the player, and what is found through it:
 * AIR's structures have no headers here, so their fields are read by offset (armv7 layout). */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"

#define FIELD(object, offset, type) (*(type *)((char *)(object) + (offset)))

#define VIEW_PLAYER(view) FIELD(view, 32, void *) /* its CorePlayer */
#define VIEW_DISPLAY_LIST(view) FIELD(view, 36, void *)

#define OBJECT_PARENT(so) FIELD(so, 12, char *) /* SObject: something on the stage */
#define OBJECT_CHARACTER(so) FIELD(so, 28, char *)
#define CHARACTER_TYPE(character) FIELD(character, 256, int)
#define EDIT_TEXT 9

#define TEXT_FLAGS(rich_edit) FIELD(rich_edit, 8, int)
#define TEXT_NOT_SELECTABLE 4096
#define TEXT_FIRST_LINE(rich_edit) FIELD(rich_edit, 68, int) /* the first line shown, from 0 */

/* Runs fn with the player entered, as for an event of its own. view: NULL if there is no stage yet.
   0: there is no player. */
int reflashed_enter(void (*fn)(void *view, void *arg), void *arg);
/* The same for what needs the CorePlayer only; not run without a stage */
int reflashed_enter_with(void (*fn)(void *player, void *arg), void *arg);

void *reflashed_focused_object(void *display_list); /* the SObject that has the focus */
char *reflashed_rich_edit(void *object); /* a text field's RichEdit; NULL for other objects */
char *reflashed_selectable_text(void *object); /* the same, if its text can be selected */

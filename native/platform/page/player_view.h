/* The stage's coreplayer::View, for code of ours that runs inside the player, and what is found through it.
 */
#pragma once
#include "../../air_names.h"
#include "../fields.h"

// RichEdit
#define TEXT_FLAGS 8
#define TEXT_FIRST_LINE 68  // the first line shown, from 0

enum { NOT_SELECTABLE = 4096 };  // TEXT_FLAGS

/* Runs fn with the player entered, as for an event of its own. view: NULL if there is no stage yet.
   0: there is no player. */
int reflashed_enter(void (*fn)(void *view, void *arg), void *arg);
/* The same for what needs the CorePlayer only; not run without a stage */
int reflashed_enter_with(void (*fn)(void *player, void *arg), void *arg);

/* a mouse position on the screen, as the View wants it (full_screen.c) */
void reflashed_source_pixels(const void *view, int *x, int *y);

void *reflashed_focused_object(void *display_list); /* the SObject that has the focus */
char *reflashed_rich_edit(void *object); /* a text field's RichEdit; NULL for other objects */
char *reflashed_selectable_text(void *object); /* the same, if its text can be selected */

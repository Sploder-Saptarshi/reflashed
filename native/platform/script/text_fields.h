// Text fields as the desktop player has them; AIR for iOS puts a native UITextField over a focused one.
//   text_drawing.c   the selection and the caret
//   text_caret.c     the caret blinks
//   text_keys.c      the Windows player's keys, and the Edit menu
//   ../page/clipboard.c
#pragma once
#include <stdint.h>
#include "../../air-names.h"
#include "../fields.h"

// RichEdit
#define EDIT_FLAGS 8

enum { IS_PASSWORD = 16, SHOWS_NO_CARET = 0x10000 };

#define EDIT_CLIP 16  // Rect
#define EDIT_SCROLLED_X 72
#define EDIT_LINES 96  // Line**
#define EDIT_CARET_IS_ON 302  // blinking: _Bool
#define EDIT_DEVICE 304  // EDevice*
#define EDIT_ANCHOR 368  // the selection's two ends, as indices into the text; the same without one
#define EDIT_CARET 372
#define EDIT_OBJECT 680  // SObject*

_Bool RichEdit_IsReadOnly(void *edit);

static inline _Bool has_selection(void *edit) {
  return FIELD(edit, EDIT_ANCHOR, int) != FIELD(edit, EDIT_CARET, int);
}

// The Edit menu's items; text_keys.c, for platform/page
int reflashed_edit_items(void *edit);
void reflashed_edit_do(void *edit, int item);
// text_caret.c
void reflashed_caret_show(void *edit);

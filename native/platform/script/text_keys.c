// The keys of text fields, and their Edit menu. RichEdit has the Mac player's bindings (Alt+arrow a word,
// Command+arrow or Home/End the line or the text); this gives it the Windows player's.
// native/retarget/text_selection.py and ir-patches.txt send the two HandleKeyPress here.
#include "text_fields.h"

typedef struct {
  int code, unused;
  _Bool is_special, shift, control, alt, command;  // is_special: the code is a SpecialKey
  unsigned char unused2[3];
  int unused3, unused4;
} FlashKey;

typedef enum {
  LEFT = 1,
  RIGHT = 2,
  HOME = 3,
  END = 4,
  INSERT = 5,
  DELETE = 6,
  BACKSPACE = 8,
  CUT = 9,
  COPY = 10,
  PASTE = 11,
  SELECT_ALL = 12,
  ENTER = 13,
} SpecialKey;

_Bool air_orig_RichEditKey(void *edit, const FlashKey *key);
_Bool air_orig_ViewKey(void *view, const FlashKey *key, _Bool flag, int *result);

static int command_of_letter(int letter) {
  switch (letter | 32) {
  case 'a': return SELECT_ALL;
  case 'c': return COPY;
  case 'v': return PASTE;
  case 'x': return CUT;
  default: return 0;
  }
}

static void use_control_letters(FlashKey *key) {
  int command = !key->is_special && key->control && !key->alt ? command_of_letter(key->code) : 0;
  if (command) {
    key->code = command;
    key->is_special = 1;
    key->control = key->shift = 0;
  }
}

// Control+Insert, Shift+Insert and Shift+Delete: only text fields know them
static void use_insert_keys(FlashKey *key) {
  if (!key->is_special) {
    return;
  }
  if (key->control && key->code == INSERT) {
    key->code = COPY;
    key->control = 0;
  } else if (!key->control && key->shift && (key->code == INSERT || key->code == DELETE)) {
    key->code = key->code == INSERT ? PASTE : CUT;
    key->shift = 0;
  }
}

// From Windows' modifiers to the Mac's
static void use_moving_keys(FlashKey *key) {
  switch (key->code) {
  case LEFT:
  case RIGHT:
  case DELETE:
  case BACKSPACE:
    if (key->control) {  // a word
      key->control = 0;
      key->alt = 1;
    }
    break;
  case HOME:
  case END:
    if (key->control) {  // the text
      key->control = 0;
    } else {  // the line
      key->code = key->code == HOME ? LEFT : RIGHT;
      key->command = 1;
    }
    break;
  case ENTER: key->shift = 0; break;
  default: break;
  }
}

_Bool RichEdit_HandleKeyPress(void *edit, const FlashKey *pressed) {
  FlashKey key = *pressed;
  use_insert_keys(&key);
  use_control_letters(&key);
  if (key.is_special) {
    use_moving_keys(&key);
  } else if (key.control && !key.alt) {
    return 0;
  }
  reflashed_caret_show(edit);
  return air_orig_RichEditKey(edit, &key);
}

// Without a text field the focused object gets cut, copy, paste and selectAll events; without a focus nobody
// does
_Bool View_HandleKeyPress(void *view, const FlashKey *pressed, _Bool flag, int *result) {
  FlashKey key = *pressed;
  use_control_letters(&key);
  return air_orig_ViewKey(view, &key, flag, result);
}

// ---- The Edit menu of a selectable text field (platform/page/player_commands.c)

static const SpecialKey menu_keys[] = {CUT, COPY, PASTE, DELETE, SELECT_ALL};

enum { MENU_ITEMS = sizeof menu_keys / sizeof *menu_keys };

// The enabled items, a bit each in the order of menu_keys, as in Flash Player: a password can't be copied, a
// read-only field can't change. Paste is left to the page (is there a clipboard?), so its bit only says that
// the field takes one.
int reflashed_edit_items(void *edit) {
  _Bool selects = has_selection(edit), is_editable = !RichEdit_IsReadOnly(edit);
  _Bool is_copyable = selects && !(FIELD(edit, EDIT_FLAGS, int) & IS_PASSWORD);
  _Bool enabled[MENU_ITEMS] = {is_copyable && is_editable, is_copyable, is_editable, selects && is_editable,
                               1};
  int bits = 0;
  for (int i = 0; i < MENU_ITEMS; i++) {
    bits |= enabled[i] << i;
  }
  return bits;
}

void reflashed_edit_do(void *edit, int item) {
  if (item < 0 || item >= MENU_ITEMS || !(reflashed_edit_items(edit) >> item & 1)) {
    return;
  }
  FlashKey key = {.code = menu_keys[item], .is_special = 1};
  air_orig_RichEditKey(edit, &key);
}

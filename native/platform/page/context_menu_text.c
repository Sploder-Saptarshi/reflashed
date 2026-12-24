// The menu to open, as text for the page (src/player/host/page/menu.ts, which applies the caption rules):
//   B<built-in items> <the movie's version>\n
// then for each custom item
//   <index>\t<flags>\t<caption>\n      flags: bit 0 separatorBefore, bit 1 enabled, bit 2 visible
#include "context_menu.h"

#define DISPLAY_LIST_SHOW_MENU 481  // DisplayList: Stage.showMenu

enum { MAX_CAPTION = 1024 };

static char text[32768];
static int length;
static _Bool unread;

static void put(char c) {
  if (length < (int)sizeof text - 1) {
    text[length++] = c;
    text[length] = 0;
  }
}

static void put_number(unsigned value) {
  if (value >= 10) {
    put_number(value / 10);
  }
  put('0' + value % 10);
}

// Stage.showMenu and showDefaultContextMenu false hide the built-in items (up to Print...) and keep the
// movie's own
void reflashed_ctxmenu_text_start(void *player, char *display_list, unsigned built_in_items) {
  length = 0;
  unread = 1;
  put('B');
  put_number(display_list[DISPLAY_LIST_SHOW_MENU] ? built_in_items : 0);
  put(' ');
  put_number(CorePlayer_CalcCorePlayerVersion(player));
  put('\n');
}

void reflashed_ctxmenu_text_item(int index, _Bool separator_before, _Bool enabled, _Bool visible,
                                 const char *caption, int caption_length) {
  put_number(index);
  put('\t');
  put('0' + (separator_before | enabled << 1 | visible << 2));
  put('\t');
  for (int i = 0; i < caption_length && i < MAX_CAPTION; i++) {
    put(caption[i] == '\n' || caption[i] == '\t' ? ' ' : caption[i]);
  }
  put('\n');
}

const char *reflashed_ctxmenu_items(void) {
  _Bool opened = unread;
  unread = 0;
  return opened ? text : NULL;
}

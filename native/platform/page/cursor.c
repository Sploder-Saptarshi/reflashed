// The mouse cursor. AIR for iOS has none (CTPlayer::SupportsCursor and UpdateCursorImpl return false); here
// it does what the desktop player's PlatformPlayerBase::UpdateCursorImpl does, and the page sets the
// element's CSS cursor (src/player/host/page/cursor.ts). native/retarget/weak-symbols.txt makes AIR's two
// definitions weak.
#include "../../air-names.h"
#include "cursor.h"

// WindowCursorType. 2 is a pointing hand (buttons, links), 3 an open hand, 4 an I-beam (text), 6 the movie's
// own
enum { HIDDEN = 0, ARROW = 1, MOUSE_LOCKED = 5, FIRST_MOVIES_CURSOR = 100 };

void host_cursor(int type);  // a WindowCursorType, or FIRST_MOVIES_CURSOR + the number of the movie's own

static int players = ARROW;
static int movies = -1;
static int on_page = -1;

static int current(void) {
  if (players == HIDDEN || players == MOUSE_LOCKED) {
    return HIDDEN;
  }
  return movies >= 0 ? FIRST_MOVIES_CURSOR + movies : players;
}

static void update(void) {
  if (current() != on_page) {
    reflashed_cursor_refresh();
  }
}

void reflashed_cursor_refresh(void) {
  on_page = current();
  host_cursor(on_page);
}

void reflashed_cursor_show(int type) {
  players = type;
  update();
}

void reflashed_cursor_use(int movies_cursor) {
  movies = movies_cursor;
  update();
}

_Bool CTPlayer_SupportsCursor(void *player) {
  (void)player;
  return 1;
}

_Bool CTPlayer_UpdateCursorImpl(void *player, int type) {
  (void)player;
  reflashed_cursor_show(type);
  return 1;
}

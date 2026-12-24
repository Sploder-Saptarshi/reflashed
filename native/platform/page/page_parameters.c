// The HTML parameters, and options that Ruffle has and sites set for it, before the movie's first frame. The
// movie's own scripts can change most of them later.
//
// AIR's CorePlayer keeps all of Flash Player's rules for allowScriptAccess and allowNetworking
// (CorePlayer::BrowserInteractionPermitted: "sameDomain" compares the movie's domain with the page's;
// FlashSecurity::URLRequestPermitted; the errors #2051, #2060, #2137, #2146), but nothing sets the two.
#include "page.h"

// CorePlayer
#define PLAYER_GLOBALS 32  // CoreGlobals*
#define PLAYER_HAS_BASE 352  // bool
#define PLAYER_BASE 2216  // char*
// CoreGlobals: what CorePlayer::DoesExecutionResultFromUserAction looks at
#define GLOBALS_NEEDS_NO_USER_ACTION 227
#define DISPLAY_LIST_MENU 481  // DisplayList: Stage.showDefaultContextMenu
// ScriptPlayer: frames a second, then milliseconds a frame (Stage.frameRate's setter)
#define MOVIE_FRAME_RATE 528

enum { USUAL_SCRIPT_SECONDS = 15, MAX_BASE = 4096 };

int reflashed_projector;

extern int reflashed_script_extra;  // jit/interrupts.cpp; ActionScript 1's limit is
                                    // src/player/host/host-options.ts's
extern char reflashed_fp_version[15];  // capabilities.c: "WIN 32,0,0,465"

void *memcpy(void *, const void *, size_t);
void DisplayList_setTransparentBackground(void *display_list, _Bool on);
void CorePlayer_SetQualityStr(void *player, const char *quality);
_Bool CorePlayer_SetOutboundScriptAccess(void *player, const char *access);
_Bool CorePlayer_SetAllowNetworking(void *player, const char *networking);
_Bool CorePlayer_SetAllowFullScreen(void *player, const char *allow);
_Bool CorePlayer_SetAllowFullScreenInteractive(void *player, const char *allow);

static char *the_player;

// One parameter, until the next is read; NULL when the page does not set it
static const char *get(PageParameter which) {
  static char text[MAX_BASE];
  return host_page_param(which, text, sizeof text) > 0 ? text : NULL;
}

static _Bool is_off(PageParameter which) {
  const char *text = get(which);
  return text && (reflashed_same_word(text, "false") || reflashed_same_word(text, "0") ||
                  reflashed_same_word(text, "no"));
}

static int to_number(const char *text) {
  int value = 0;
  for (; *text >= '0' && *text <= '9' && value < 100000; text++) {
    value = value * 10 + *text - '0';
  }
  return value;
}

static void set_permissions(char *player) {
  const char *text;
  if ((text = get(ALLOW_SCRIPT_ACCESS))) {
    CorePlayer_SetOutboundScriptAccess(player, text);
  }
  if ((text = get(ALLOW_NETWORKING))) {
    CorePlayer_SetAllowNetworking(player, text);
  }
  // AIR allows both unless told otherwise
  text = get(ALLOW_FULL_SCREEN);
  CorePlayer_SetAllowFullScreen(player, text ? text : "false");
  text = get(ALLOW_FULL_SCREEN_INTERACTIVE);
  CorePlayer_SetAllowFullScreenInteractive(player, text ? text : "false");
}

// The major version, in "WIN 32,0,0,465"
static void set_version(int major) {
  if (major <= 0 || major >= 100) {
    return;
  }
  char *digit = reflashed_fp_version + 4;
  if (major > 9) {
    *digit++ = '0' + major / 10;
  }
  *digit++ = '0' + major % 10;
  memcpy(digit, ",0,0,0", 7);
}

static void set_look(char *display_list) {
  const char *text;
  if ((text = get(SCALE))) {
    reflashed_look_set_scale(display_list, text);
  }
  if ((text = get(SALIGN))) {
    reflashed_look_set_align(display_list, text);
  }
  reflashed_look_force(display_list, get(FORCE_SCALE) != NULL, get(FORCE_ALIGN) != NULL);
  if ((text = get(WMODE)) && reflashed_same_word(text, "transparent")) {
    DisplayList_setTransparentBackground(display_list, 1);  // and no bgcolor
  } else if ((text = get(BGCOLOR))) {
    reflashed_look_set_background(display_list, text);
  }
  if (is_off(MENU)) {
    display_list[DISPLAY_LIST_MENU] = 0;
  }
}

// When the player asks for the main movie's FlashVars (flash_vars.c)
void reflashed_page_params(char *player) {
  const char *text;
  the_player = player;
  if (get(AS_PROJECTOR)) {
    reflashed_projector = 1;
    FIELD(player, PLAYER_GLOBALS, char *)[GLOBALS_NEEDS_NO_USER_ACTION] = 1;
  }
  set_permissions(player);

  char *display_list = FIELD(player, PLAYER_DISPLAY_LIST, char *);
  if (!display_list) {
    return;
  }
  if ((text = get(SCRIPT_SECONDS))) {
    reflashed_script_extra = (to_number(text) - USUAL_SCRIPT_SECONDS) * 1000;
  }
  if ((text = get(PLAYER_VERSION))) {
    set_version(to_number(text));
  }
  if ((text = get(BASE))) {
    FIELD(player, PLAYER_BASE, char *) = CreateStr(text);
    player[PLAYER_HAS_BASE] = 1;
  }
  set_look(display_list);
  if ((text = get(QUALITY))) {
    CorePlayer_SetQualityStr(player, text);
  }

  char *main_movie = FIELD(player, PLAYER_MAIN_MOVIE, char *);
  if (main_movie && is_off(PLAY)) {
    FIELD(main_movie, THREAD_FLAGS, uint16_t) &= ~PLAYS;
  }
  if (main_movie && is_off(LOOP)) {
    FIELD(main_movie, THREAD_FLAGS, uint16_t) &= ~LOOPS;
  }
}

// A frame rate in place of the movie's own: src/player/frame-loop.ts gives it before every turn
__attribute__((export_name("reflashed_page_rate"))) void reflashed_page_rate(double rate) {
  char *main_movie = the_player ? FIELD(the_player, PLAYER_MAIN_MOVIE, char *) : NULL;
  if (main_movie && rate >= .01) {
    double rate_and_time[2] = {rate, 1000 / rate};
    memcpy(main_movie + MOVIE_FRAME_RATE, rate_and_time, sizeof rate_and_time);
  }
}

__attribute__((export_name("reflashed_page_scale"))) int reflashed_page_scale(void) {
  char *display_list = the_player ? FIELD(the_player, PLAYER_DISPLAY_LIST, char *) : NULL;
  return display_list ? reflashed_look_scale_word(display_list) : 0;
}

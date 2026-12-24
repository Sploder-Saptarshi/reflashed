/* Commands of the page (src/player/host/page/commands.ts has the same numbers), most of them the context
 * menu's. PlayerDebugger's handlers do the work. */
#include "player_view.h"

void PlayerDebugger_OnZoomIn(void *);
void PlayerDebugger_OnZoomOut(void *);
void PlayerDebugger_OnZoom100(void *);
void DisplayList_Home(void *);
void PlayerDebugger_OnTogglePlay(void *);
void PlayerDebugger_OnToggleLoop(void *);
void PlayerDebugger_OnRewind(void *);
void CorePlayer_SetQualityStr(void *player, const char *q);
void CorePlayer_GotoFrame(void *player, int f);
int reflashed_ctxmenu_select_item(int index); /* context_menu.c */
int reflashed_storage_usage(void *player, int is_limit_changed); /* platform/system/shared_object_limits.c */
void reflashed_fullscreen(void *view, int arg); /* full_screen.c */
void reflashed_edit_do(void *re, int item); /* platform/script/text_keys.c */

enum command {
  ZOOM_IN = 1,
  ZOOM_OUT,
  ZOOM_100, /* natural size */
  PLAY,
  LOOP,
  REWIND,
  QUALITY, /* argument: "low", "medium", "high" or "best" */
  FORWARD,
  BACK,
  CUSTOM_ITEM, /* argument: its index */
  STATE,
  EDIT, /* argument: 0 Cut, 1 Copy, 2 Paste, 3 Delete, 4 Select All */
  STORAGE, /* -> what the site's storage uses. argument 1: its limit has changed */
  SHOW_ALL,
  FULL_SCREEN, /* argument: 0 the page left it, 2 its keyboard was allowed */
  THREAD_WORD =
      100, /* and up to 139 -> a word of the main timeline's ScriptThread: 119 its frame, for example */
};

struct request {
  int command;
  const char *argument;
  int result;
};

/* bit 0 loop, bit 1 playing, bit 16 zoomed in, bit 17 at 100%. With salign, 100% is a camera rectangle too,
   as a zoom is: is_natural_size tells them apart. */
static int state(char *main_timeline, char *display_list, _Bool is_natural_size) {
  int bits = main_timeline ? FIELD(main_timeline, THREAD_FLAGS, uint16_t) : 0;
  if (display_list) {
    _Bool has_camera = FIELD(display_list, DISPLAY_LIST_CAMERA, int) != NO_CAMERA;
    _Bool is_no_scale = (FIELD(display_list, DISPLAY_LIST_SCALE, int) & SCALE_MODE) == NO_SCALE;
    bits |= (has_camera && !is_natural_size) << 16 | (has_camera ? is_natural_size : is_no_scale) << 17;
  }
  return bits;
}

static void go_by(void *player, char *main_timeline, int frames) {
  int frame = FIELD(main_timeline, THREAD_FRAME, int) + frames;
  if (frame >= 0) {
    CorePlayer_GotoFrame(player, frame);
  }
}

static void run(void *view, void *arg) {
  struct request *request = arg;
  int command = request->command, number = (int)(uintptr_t)request->argument;
  if (!view) {
    return;
  }

  char *player = FIELD(view, VIEW_PLAYER, void *), *display_list = FIELD(view, VIEW_DISPLAY_LIST, void *);
  char *debugger = player + PLAYER_DEBUGGER;
  char *main_timeline = FIELD(player, PLAYER_MAIN_MOVIE, char *);
  static _Bool is_natural_size;
  if (command >= ZOOM_IN && command <= ZOOM_100) {
    is_natural_size = command == ZOOM_100;
  } else if (command == SHOW_ALL) {
    is_natural_size = 0;
  }

  request->result = 1;
  switch (command) {
  case ZOOM_IN: PlayerDebugger_OnZoomIn(debugger); break;
  case ZOOM_OUT: PlayerDebugger_OnZoomOut(debugger); break;
  case ZOOM_100: PlayerDebugger_OnZoom100(debugger); break;
  case SHOW_ALL: DisplayList_Home(display_list); break;
  case PLAY: PlayerDebugger_OnTogglePlay(debugger); break;
  case LOOP: PlayerDebugger_OnToggleLoop(debugger); break;
  case REWIND: PlayerDebugger_OnRewind(debugger); break;
  case QUALITY:
    if (request->argument) {
      CorePlayer_SetQualityStr(player, request->argument);
    }
    break;
  case FORWARD:
  case BACK:
    if (main_timeline) {
      go_by(player, main_timeline, command == FORWARD ? 1 : -1);
    }
    break;
  case CUSTOM_ITEM: request->result = reflashed_ctxmenu_select_item(number); break;
  case EDIT: {
    void *text = reflashed_selectable_text(reflashed_focused_object(display_list));
    if (text) {
      reflashed_edit_do(text, number);
    }
    break;
  }
  case STORAGE: request->result = reflashed_storage_usage(player, number); break;
  case FULL_SCREEN: reflashed_fullscreen(view, number); break;
  case STATE: request->result = state(main_timeline, display_list, is_natural_size); break;
  default:
    if (command >= THREAD_WORD && command < THREAD_WORD + 40 && main_timeline) {
      request->result = FIELD(main_timeline, (command - THREAD_WORD) * 4, int);
    }
    break;
  }
}

int reflashed_player_cmd(int command, const char *argument) {
  struct request request = {command, argument, 0};
  reflashed_enter(run, &request);
  return request.result;
}

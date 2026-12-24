// The methods that scripts call on the movie's element (SetVariable, GotoFrame, TGetProperty, ...). The
// player has the functions; the browser's plug-in called them. src/element/flash-api.ts is the other side.
#include "page.h"

// The numbers are flash-api.ts's too. From CURRENT_FRAME on, the first text is the target's path
typedef enum {
  GET_VARIABLE = 1,
  SET_VARIABLE,
  GOTO_FRAME,
  PLAY_MOVIE,
  STOP_MOVIE,
  IS_PLAYING,
  TOTAL_FRAMES,
  ZOOM,
  PAN,
  SET_ZOOM_RECT,
  LOAD_MOVIE,
  CURRENT_FRAME = 20,
  CURRENT_LABEL,
  TARGET_GOTO_FRAME,
  TARGET_GOTO_LABEL,
  TARGET_PLAY,
  TARGET_STOP,
  GET_PROPERTY,
  SET_PROPERTY,
  CALL_LABEL,
  CALL_FRAME,
} Method;

typedef struct {
  Method method;
  const char *first, *second;
  int number;
  int numbers[4];
  int result;
  char *text;  // of a method that answers one
} Call;

// ScriptThread
#define THREAD_FRAME 76  // the current one, from 0
#define THREAD_FRAMES 96  // how many
#define THREAD_OBJECT 152  // ThreadScriptObject*
#define OBJECT_CONTEXT 48  // ScriptObject: SecurityContext*
#define DISPLAY_LIST_VIEW 668
// URLRequest
#define REQUEST_URL 32
#define REQUEST_WINDOW 36
#define REQUEST_CONTEXT 68
#define REQUEST_SIZE 88

int reflashed_enter_with(void (*function)(void *player, void *arg), void *arg);  // player_view.c
char *CorePlayer_GetVariable(void *player, void *thread, const char *name);
void CorePlayer_SetVariable(void *player, void *thread, const char *name, const char *value);
char *CorePlayer_GetPropertyStr(void *player, void *thread, int property);
void CorePlayer_SetPropertyStr(void *player, void *thread, int property, const char *value);
void *CorePlayer_FindTargetThread(void *player, void *thread, const char *path, int access, void *context);
_Bool CorePlayer_CallFrame(void *player, void *thread, int frame);
void CorePlayer_GotoFrame(void *player, int frame);
void CorePlayer_DoActions(void *player, _Bool flag);
_Bool CorePlayer_AddURLRequest(void *player, void *request);
void View_CheckUpdate(void *view);
void ScriptThread_Seek(void *thread, int frame);
void ScriptThread_Play(void *thread, _Bool flag);
void ScriptThread_StopPlay(void *thread);
int ScriptThread_FindLabel(void *thread, const char *label, int from, _Bool exact);
char *ScriptThread_FindFrameLabel(void *thread, int frame);
void DisplayList_Zoom(void *display_list, int percent);
void DisplayList_Pan(void *display_list, int x, int y, int mode);
void DisplayList_SetZoomRect(void *display_list, int left, int top, int right, int bottom);
extern void *FixedMalloc_instances;
void *FixedMalloc_OutOfLineAlloc(void *heap, unsigned long size, int options);
void *URLRequest_construct(void *request, void *player);

static int at_least_0(int value) {
  return value < 0 ? 0 : value;
}

static void *context_of(char *thread) {
  char *object = thread ? FIELD(thread, THREAD_OBJECT, char *) : NULL;
  return object ? FIELD(object, OBJECT_CONTEXT, void *) : NULL;
}

// What the call set off, as CorePlayer::GotoFrame ends
static void settle(char *player) {
  CorePlayer_DoActions(player, 0);
  char *display_list = FIELD(player, PLAYER_DISPLAY_LIST, char *);
  void *view = display_list ? FIELD(display_list, DISPLAY_LIST_VIEW, void *) : NULL;
  if (view) {
    View_CheckUpdate(view);
  }
}

// ActionGetURL's request, for a level
static _Bool load_movie(char *player, char *main_movie, const char *url, const char *level) {
  char *request = FixedMalloc_OutOfLineAlloc(FixedMalloc_instances, REQUEST_SIZE, 1);
  URLRequest_construct(request, player);
  FIELD(request, REQUEST_URL, char *) = CreateStr(url);
  FIELD(request, REQUEST_WINDOW, char *) = CreateStr(level);
  FIELD(request, REQUEST_CONTEXT, void *) = context_of(main_movie);
  return CorePlayer_AddURLRequest(player, request);
}

static void answer_text(Call *call, char *text) {
  call->text = text;
  call->result = text != NULL;
}

static void call_movie(char *player, char *movie, char *display_list, Call *call) {
  const int *numbers = call->numbers;
  switch (call->method) {
  case GET_VARIABLE: answer_text(call, CorePlayer_GetVariable(player, movie, call->first)); break;
  case SET_VARIABLE:
    CorePlayer_SetVariable(player, movie, call->first, call->second);
    settle(player);
    break;
  case GOTO_FRAME: {
    int last = FIELD(movie, THREAD_FRAMES, int) - 1;
    CorePlayer_GotoFrame(player, at_least_0(call->number > last ? last : call->number));
    break;
  }
  case PLAY_MOVIE: ScriptThread_Play(movie, 1); break;
  case STOP_MOVIE: ScriptThread_StopPlay(movie); break;
  case IS_PLAYING: call->result = (FIELD(movie, THREAD_FLAGS, uint16_t) & PLAYS) != 0; break;
  case TOTAL_FRAMES: call->result = FIELD(movie, THREAD_FRAMES, int); break;
  case ZOOM: DisplayList_Zoom(display_list, call->number); break;
  case PAN: DisplayList_Pan(display_list, numbers[0], numbers[1], call->number); break;
  case SET_ZOOM_RECT:
    DisplayList_SetZoomRect(display_list, numbers[0], numbers[1], numbers[2], numbers[3]);
    break;
  case LOAD_MOVIE: call->result = load_movie(player, movie, call->first, call->second); break;
  default: break;
  }
}

static void call_target(char *player, char *target, Call *call) {
  switch (call->method) {
  case CURRENT_FRAME: call->result = FIELD(target, THREAD_FRAME, int); break;
  case CURRENT_LABEL: {
    char *label = ScriptThread_FindFrameLabel(target, FIELD(target, THREAD_FRAME, int));
    call->text = label ? CreateStr(label) : NULL;
    break;
  }
  case TARGET_GOTO_FRAME:
    ScriptThread_Seek(target, at_least_0(call->number));
    settle(player);
    break;
  case TARGET_GOTO_LABEL:
  case CALL_LABEL: {
    int frame = ScriptThread_FindLabel(target, call->second, 0, 0);
    if (frame < 0) {
      call->result = 0;
      break;
    }
    if (call->method == CALL_LABEL) {
      CorePlayer_CallFrame(player, target, frame);
    } else {
      ScriptThread_Seek(target, frame);
    }
    settle(player);
    break;
  }
  case TARGET_PLAY: ScriptThread_Play(target, 1); break;
  case TARGET_STOP: ScriptThread_StopPlay(target); break;
  case GET_PROPERTY: answer_text(call, CorePlayer_GetPropertyStr(player, target, call->number)); break;
  case SET_PROPERTY:
    CorePlayer_SetPropertyStr(player, target, call->number, call->second);
    settle(player);
    break;
  case CALL_FRAME:
    CorePlayer_CallFrame(player, target, call->number);
    settle(player);
    break;
  default: break;
  }
}

static void run(void *player, void *arg) {
  Call *call = arg;
  char *display_list = FIELD(player, PLAYER_DISPLAY_LIST, char *);
  char *movie = FIELD(player, PLAYER_MAIN_MOVIE, char *);
  if (!movie || !display_list) {
    return;
  }
  if (call->method < CURRENT_FRAME) {
    call->result = 1;
    call_movie(player, movie, display_list, call);
    return;
  }
  char *target = CorePlayer_FindTargetThread(player, movie, call->first, 1, context_of(movie));
  if (target) {
    call->result = 1;
    call_target(player, target, call);
  }
}

static Call last;

// x, y, right and bottom: Pan's and SetZoomRect's. The answer: a number, -1 when it could not be called
__attribute__((export_name("reflashed_page_call"))) int reflashed_page_call(Method method, const char *first,
                                                                            const char *second, int number,
                                                                            int x, int y, int right,
                                                                            int bottom) {
  if (last.text) {
    SystemDelete(last.text);
  }
  last = (Call){method, first, second, number, {x, y, right, bottom}, -1, NULL};
  reflashed_enter_with(run, &last);
  return last.result;
}

// The last call's text, until the next
__attribute__((export_name("reflashed_page_text"))) const char *reflashed_page_text(void) {
  return last.text;
}

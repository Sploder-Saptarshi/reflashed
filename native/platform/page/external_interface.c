/* ExternalInterface for the AIR player in the browser. AIR for iOS compiles the platform side out
 * (ExternalInterface::available is false, CTPlayer::CallOut/EvalJS/AddCallback are empty);
 * native/retarget/ir-patches.txt renames those definitions so these take their place. The XML in both
 * directions is Flash's own
 * (<invoke name=...><arguments>...</arguments></invoke>, results as <string>, <number>, <object>, ...); the
 * host (src/player/host/page/external-interface.ts) turns it into page JavaScript calls and back.
 *
 * Page -> ActionScript: reflashed_ei_callin(xml) enters the player (native/retarget/keyboard_events.py
 * mode 4) and hands the request to ExternalInterfaceGlobalData::CallIn, which finds the callback that
 * addCallback registered. */
#include "player_view.h"
size_t strlen(const char *);

int host_ei_callout(const char *xml, int n); /* -> length of the result XML, kept by the host */
int host_ei_eval(const char *js, int n); /* -> length of the result string */
void host_ei_result(char *buf, int n); /* copies the last result */
void host_ei_add_callback(const char *name, int n);

void *SystemNew(size_t, int);

static char *take_result(int n) { /* the caller frees it with MMgc::SystemDelete */
  if (n < 0) {
    return NULL;
  }
  char *b = SystemNew((size_t)n + 1, 0);
  if (!b) {
    return NULL;
  }
  host_ei_result(b, n);
  b[n] = 0;
  return b;
}

int CorePlayer_GetAllowNetworking(void *player);  // 0: "all"

_Bool ExternalInterface_available(void *player) {
  return CorePlayer_GetAllowNetworking(player) == 0;
}

char *CTPlayer_CallOut(void *self, const char *xml) {
  (void)self;
  return xml ? take_result(host_ei_callout(xml, (int)strlen(xml))) : NULL;
}

char *CTPlayer_EvalJS(void *self, const char *js) {
  (void)self;
  return js ? take_result(host_ei_eval(js, (int)strlen(js))) : NULL;
}

void CTPlayer_AddCallback(void *self, const char *name) {
  (void)self;
  if (name) {
    host_ei_add_callback(name, (int)strlen(name));
  }
}

void *runtime_AIRRuntime_getRuntime(void);
void *CorePlayer_GetExternalInterfaceGlobalData(void *core);
char *_ZN27ExternalInterfaceGlobalDataCallIn(void *gd, char *xml, void *args) __asm__(
    "_ZN27ExternalInterfaceGlobalData6CallInEPcN4MMgc5GCAPI5GCRefIN7avmplus11ArrayObjectEEE");

// avmplus::ExceptionFrame, which its TRY keeps on the stack: a jmp_buf, five pointers and what the catch does
#define FRAME_CATCH_ACTION 132
#define FRAME_SIZE 136

enum { REPORT_AS_ERROR = 2 };

void ExceptionFrame_beginTry(void *frame, void *avm_core);
void ExceptionFrame_endTry(void *frame);
void ExceptionFrame_beginCatch(void *frame);
int setjmp(void *) __attribute__((returns_twice));

#define FAILED ((char *)-1)

struct callin {
  char *xml;
  char *result;
};

static void do_callin(void *view, void *arg) {
  (void)view;
  struct callin *c = arg;
  char *rt = runtime_AIRRuntime_getRuntime();
  void *core = *(void **)(rt + 52);
  void *gd = CorePlayer_GetExternalInterfaceGlobalData(core);
  if (!gd) {
    return;
  }

  // what ActionScript throws would go on to whatever called the page, or to nothing, and leave the player
  // unusable
  char frame[FRAME_SIZE] __attribute__((aligned(8)));
  ExceptionFrame_beginTry(frame, FIELD(core, PLAYER_AVM_CORE, void *));
  FIELD(frame, FRAME_CATCH_ACTION, int) = REPORT_AS_ERROR;
  if (setjmp(frame) == 0) {
    c->result = _ZN27ExternalInterfaceGlobalDataCallIn(gd, c->xml, NULL);
  } else {
    ExceptionFrame_beginCatch(frame);
    c->result = FAILED;
  }
  ExceptionFrame_endTry(frame);
}

/* exported: the request XML in wasm memory -> the result XML (owned by the player; NULL when nothing
 * answered, FAILED when ActionScript threw) */
char *reflashed_ei_callin(char *xml) {
  struct callin c = {xml, NULL};
  return reflashed_enter(do_callin, &c) ? c.result : NULL;
}

/* ExternalInterface.objectID: the id of the element the player sits in (the caller keeps no copy) */
int host_ei_object_id(char *buf, int n);

char *ExternalInterface_get__objectID(void *player, _Bool b) {
  static char id[256];
  (void)player;
  (void)b;
  return host_ei_object_id(id, sizeof id) > 0 ? id : NULL;
}

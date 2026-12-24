// The AS2 classes that Flash Player has and AIR for iOS left out of its table of native functions
// (gNativeDefs in callbacks, extended by native/retarget/ir-patches.txt): PrintJob (ASnative 111) and
// flash.automation.StageCapture (2700).
#include "../fields.h"
#include "../script/native_info.h"

int CorePlayer_CalcCorePlayerVersion(const void *player);
void ScriptObject_SetUserData(void *object, uint32_t data);
void ScriptObject_SetDestroyFunc(void *object, void (*destroy)(uint32_t object, uint32_t data));
_Bool ScriptObject_SetupNativeProperties(void *object, const char *names, void (*getter)(NativeInfo *),
                                         uint32_t first);

enum { NEW = 0, FIRST_GETTER = 1, LAST_GETTER = 9, START = 100, ADD_PAGE = 101, SEND = 102 };  // ids

// The one print job there can be. A second PrintJob made before it ends has the class but no job.
static void *job;

static void forget_job(uint32_t object, uint32_t data) {
  (void)data;
  if ((void *)(uintptr_t)object == job) {
    job = NULL;
  }
}

void reflashed_as2_printjob(NativeInfo *call);

static void make_job(void *object) {
  if (FIELD(object, OBJECT_TYPE, uint8_t)) {
    return;
  }
  FIELD(object, OBJECT_TYPE, uint8_t) = PRINT_JOB_TYPE;
  ScriptObject_SetUserData(object, 0);
  ScriptObject_SetDestroyFunc(object, forget_job);
  // The getters are numbered 1, 3, 5... in this order
  ScriptObject_SetupNativeProperties(object, "paperHeight\0paperWidth\0pageHeight\0pageWidth\0orientation\0",
                                     reflashed_as2_printjob, FIRST_GETTER);
  if (!job) {
    job = object;
  }
}

void reflashed_as2_printjob(NativeInfo *call) {
  void *object = CorePlayer_ToObject(call->player, &call->self);
  if (!object) {
    return;
  }
  if (call->id == NEW && call->is_new) {
    make_job(object);
    return;
  }
  if (FIELD(object, OBJECT_TYPE, uint8_t) != PRINT_JOB_TYPE) {
    return;
  }
  if (object != job) {
    if (CorePlayer_CalcCorePlayerVersion(call->player) > 8 && (call->id == START || call->id == ADD_PAGE)) {
      ScriptAtom_SetBoolean(&call->result, 0);
    }
    return;
  }
  switch (call->id) {
  case START:  // no printer here, as when the dialog is cancelled, which ends the job
    job = NULL;
    ScriptAtom_SetBoolean(&call->result, 0);
    break;
  case ADD_PAGE:  // without a started job
    ScriptAtom_SetBoolean(&call->result, 0);
    break;
  case SEND:  // ends the job
    job = NULL;
    break;
  default:
    // A page's size: 0 until a print dialog was accepted
    if (call->id >= FIRST_GETTER && call->id <= LAST_GETTER && call->id % 2) {
      ScriptAtom_SetNumber(&call->result, 0, call->player);
    }
    break;
  }
}

// Only for Adobe's own test automation: without it Flash Player's functions return at once too.
void reflashed_as2_stagecapture(NativeInfo *call) {
  (void)call;
}

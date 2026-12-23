// The AS2 classes that Flash Player has and AIR for iOS left out of its table of native functions
// (gNativeDefs in callbacks, extended by tools/air/irpatch.txt): PrintJob (ASnative 111) and
// flash.automation.StageCapture (2700).
#include <stdint.h>
#include <stdbool.h>

typedef struct {
  uint32_t v;
} ScriptAtom;

typedef struct {
  void *core;
  uint32_t thread;
  int argc;
  ScriptAtom *argv;
  bool isNew;
  ScriptAtom ret, self;
  int id;
} NativeInfo;

void *_ZN10CorePlayer8ToObjectERK10ScriptAtom(void *core, const ScriptAtom *);
int _ZNK10CorePlayer21CalcCorePlayerVersionEv(const void *core);
void _ZN10ScriptAtom9SetNumberEdP10CorePlayer(ScriptAtom *, double, void *core);
void _ZN10ScriptAtom10SetBooleanEb(ScriptAtom *, bool);
void _ZN12ScriptObject11SetUserDataEm(void *, uint32_t);
void _ZN12ScriptObject14SetDestroyFuncEPFvN4MMgc5GCAPI5GCRefIS_EEmE(void *,
                                                                    void (*)(uint32_t obj, uint32_t data));
bool _ZN12ScriptObject21SetupNativePropertiesEPKcPFvP10NativeInfoEj(void *, const char *,
                                                                    void (*)(NativeInfo *), uint32_t);

enum { OBJ_TYPE = 81, T_PRINTJOB = 21 };

// The one print job there can be. A second PrintJob made before it ends has the class but no job.
static void *job;

static void job_destroy(uint32_t obj, uint32_t data) {
  (void)data;
  if ((void *)obj == job) {
    job = 0;
  }
}

void air_as2_printjob(NativeInfo *ni) {
  void *o = _ZN10CorePlayer8ToObjectERK10ScriptAtom(ni->core, &ni->self);
  if (!o) {
    return;
  }
  uint8_t *type = (uint8_t *)o + OBJ_TYPE;
  if (ni->id == 0 && ni->isNew) {
    if (*type) {
      return;
    }
    *type = T_PRINTJOB;
    _ZN12ScriptObject11SetUserDataEm(o, 0);
    _ZN12ScriptObject14SetDestroyFuncEPFvN4MMgc5GCAPI5GCRefIS_EEmE(o, job_destroy);
    // the getters are numbered 1, 3, 5... in this order
    _ZN12ScriptObject21SetupNativePropertiesEPKcPFvP10NativeInfoEj(
        o, "paperHeight\0paperWidth\0pageHeight\0pageWidth\0orientation\0", air_as2_printjob, 1);
    if (!job) {
      job = o;
    }
    return;
  }
  if (*type != T_PRINTJOB) {
    return;
  }
  if (o != job) {
    if (_ZNK10CorePlayer21CalcCorePlayerVersionEv(ni->core) > 8 && (ni->id == 100 || ni->id == 101)) {
      _ZN10ScriptAtom10SetBooleanEb(&ni->ret, 0);
    }
    return;
  }
  switch (ni->id) {
  case 1:
  case 3:
  case 5:
  case 7:
  case 9:  // a page's size: 0 until a print dialog was accepted
    _ZN10ScriptAtom9SetNumberEdP10CorePlayer(&ni->ret, 0, ni->core);
    break;
  case 100:  // start(): no printer here, as when the dialog is cancelled, which ends the job
    job = 0;
    _ZN10ScriptAtom10SetBooleanEb(&ni->ret, 0);
    break;
  case 102:  // send() ends the job
    job = 0;
    break;
  case 101:  // addPage() without a started job
    _ZN10ScriptAtom10SetBooleanEb(&ni->ret, 0);
    break;
  }
}

// Only for Adobe's own test automation: without it Flash Player's functions return at once too.
void air_as2_stagecapture(NativeInfo *ni) {
  (void)ni;
}

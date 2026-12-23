// AVM1 in the AIR player. AIR for iOS cannot run ActionScript it did not compile ahead of time, so
// ScriptThread::DoTag calls this hook (CorePlayer's AOT warning callback) before queueing a DoAction tag, and
// it puts up an alert. This player runs that ActionScript (AVM1 is lifted from Flash Player 35, AS3 runs in
// AIR's interpreter and the JIT), so the hook does nothing; tools/air/weaken.txt makes AIR's own definition
// weak.
void _Z27showAOTUncompiledABCWarningv(void) {}

// The FP35 Debugger's assert report, which the lifted code calls where an assert fails (the code then goes
// on, as it does in FP35): printed to the page log.
int printf(const char *, ...);

void _Z12mpi_debugstrPKc(const char *msg) {
  printf("[avm1] %s\n", msg);
}

void _ZN7avmplus13_AvmAssertMsgEiPKc(int cond, const char *msg) {
  if (!cond) {
    printf("[avm1] %s", msg);
  }
}

void __stack_chk_fail(void) {
  printf("[avm1] stack check failed\n");
}

// The AS2 globals (Math, String, MovieClip and its drawing methods, setInterval, XML and the rest). Flash
// Player 35's CorePlayer::InitGlobalObject makes them by playing a built-in AS2 movie: one frame of
// ActionScript that builds each class from ASnative functions. AIR for iOS left that movie out and calls
// InitGlobalsWithoutScript, which makes only a few objects. This replaces it (weaken.txt) and does what FP35
// does there: push the movie into the setup ScriptPlayer, finish it, stop it and run its actions.
// tools/air/fp35global.py copies the movie out of FP35 into the work directory and the build compiles it in
// as fp35_global_swf (Adobe's data, never in the repo).
extern const unsigned char fp35_global_swf[] __attribute__((weak));
extern const int fp35_global_swf_len __attribute__((weak));
void _ZN12ScriptPlayer11PushDataBufEPKhiPbb(void *sp, const unsigned char *data, int len, _Bool *, _Bool);
void _ZN12ScriptPlayer16PushDataCompleteEv(void *sp);
void _ZN12ScriptThread8StopPlayEv(void *thread);
void _ZN10CorePlayer12ForceActionsEN4MMgc5GCAPI5GCRefI12ScriptPlayerEE(void *cp, void *sp);

void _Z24InitGlobalsWithoutScriptP10CorePlayerN4MMgc5GCAPI5GCRefI12ScriptPlayerEENS3_I12ScriptObjectEE(
    void *cp, void *sp, void *global) {
  if (!&fp35_global_swf_len) {
    printf("[avm1] no AS2 setup movie in this build: AS2 globals missing\n");
    return;
  }
  _ZN12ScriptPlayer11PushDataBufEPKhiPbb(sp, fp35_global_swf, fp35_global_swf_len, 0, 0);
  _ZN12ScriptPlayer16PushDataCompleteEv(sp);
  _ZN12ScriptThread8StopPlayEv(sp);  // ScriptThread is ScriptPlayer's first base
  _ZN10CorePlayer12ForceActionsEN4MMgc5GCAPI5GCRefI12ScriptPlayerEE(cp, sp);
}

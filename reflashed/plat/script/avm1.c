// AVM1 in the AIR player. AIR for iOS cannot run ActionScript it did not compile ahead of time, so
// ScriptThread::DoTag calls this hook (CorePlayer's AOT warning callback) before queueing a DoAction tag, and
// it puts up an alert. This player runs that ActionScript (AVM1 is lifted from Flash Player 35, AS3 runs in
// AIR's interpreter and the JIT), so the hook does nothing; reflashed/retarget/weak-symbols.txt makes AIR's
// own definition weak.
#include "../../air-names.h"

void showAOTUncompiledABCWarning(void) {}

// The FP35 Debugger's assert report, which the lifted code calls where an assert fails (the code then goes
// on, as it does in FP35): printed to the page log.
int printf(const char *, ...);

void mpi_debugstr(const char *msg) {
  printf("[avm1] %s\n", msg);
}

void _AvmAssertMsg(int cond, const char *msg) {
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
// InitGlobalsWithoutScript, which makes only a few objects. This replaces it (weak-symbols.txt) and does what
// FP35 does there: push the movie into the setup ScriptPlayer, finish it, stop it and run its actions.
// reflashed/fp35/global_movie.py copies the movie out of FP35 into the work directory and the build compiles
// it in as fp35_global_swf (Adobe's data, never in the repo).
extern const unsigned char fp35_global_swf[] __attribute__((weak));
extern const int fp35_global_swf_len __attribute__((weak));
void ScriptPlayer_PushDataBuf(void *sp, const unsigned char *data, int len, _Bool *, _Bool);
void ScriptPlayer_PushDataComplete(void *sp);
void ScriptThread_StopPlay(void *thread);
void CorePlayer_ForceActions(void *cp, void *sp);

void InitGlobalsWithoutScript(void *cp, void *sp, void *global) {
  if (!&fp35_global_swf_len) {
    printf("[avm1] no AS2 setup movie in this build: AS2 globals missing\n");
    return;
  }
  ScriptPlayer_PushDataBuf(sp, fp35_global_swf, fp35_global_swf_len, 0, 0);
  ScriptPlayer_PushDataComplete(sp);
  ScriptThread_StopPlay(sp);  // ScriptThread is ScriptPlayer's first base
  CorePlayer_ForceActions(cp, sp);
}

// AVM1 in the AIR player. AIR for iOS cannot run ActionScript it did not compile ahead of time, so ScriptThread::DoTag
// calls this hook (CorePlayer's AOT warning callback) before queueing a DoAction tag, and it puts up an alert. This
// player runs that ActionScript (AVM1 is lifted from Flash Player 35, AS3 runs in AIR's interpreter and the JIT), so the
// hook does nothing; tools/air/weaken.txt makes AIR's own definition weak.
void _Z27showAOTUncompiledABCWarningv(void) {}

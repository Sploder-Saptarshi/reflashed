// Scripts that run too long.
#include <stdbool.h>
// "A script in this movie is causing Adobe Flash Player to run slowly": AVM1 asks after 15 seconds
// (CorePlayer::CheckScriptStuck).
__attribute__((import_module("env"), import_name("host_kill_script"))) int host_kill_script(void);

bool _ZN8CTPlayer19AskToKillScriptImplEN4MMgc5GCAPI5GCRefIN10coreplayer4ViewEEE(void *player, int view) {
  return host_kill_script() != 0;
}

// AVM2 throws errors #1502 and #1503 (jit/airjit.cpp, air_script_timeout). avmplus::EnterScriptTimeout's
// constructor, whose start of the clock AIR leaves out: `on` says that the destructor has to stop it.
bool _ZN7avmplus13PlayerAvmCore12StartTimeoutEv(void *core);

void air_enter_timeout(
    struct {
      void *core;
      bool on;
    } * t,
    void *core) {
  t->core = core;
  t->on = core && _ZN7avmplus13PlayerAvmCore12StartTimeoutEv(core);
}

// Out of memory: AIR takes the player down from inside itself and waits for its own thread to end, so the
// page would hang. The movie stops instead, with the message on the console and the element's error.
int printf(const char *, ...);

void _ZN10CorePlayer19OutOfMemoryShutdownEv(void *player) {
  printf("Out of memory: the movie has been stopped.\n");
  __builtin_trap();
}

// JSON and XML check the memory stack at every level, but their levels are cheap there and dear on the
// browser's own stack, whose end cannot be caught. irpatch.txt gives each level some bytes more, so that
// error #1023 comes first; this keeps them.
void air_stack_pad(void *p) {
  __asm__ volatile("" ::"r"(p));
}

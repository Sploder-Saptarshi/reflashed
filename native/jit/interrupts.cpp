/* Stops scripts that run too long, and lets workers have their turn.
 *
 * There is one thread, so what Flash does from others is done from the check at every loop's back edge: a
 * script is stopped after 15 seconds (#1502, then #1503), and workers (platform/threads/green_threads.c) get
 * their turn. Compiled code counts in reflashed_poll_left and comes to handleInterruptToplevel once in a
 * while; the interpreter comes at every turn, because `interrupted` is left at SafepointPoll.
 */
#include "jit.h"

using namespace avmplus;
extern "C" {
bool reflashed_slice_poll(void);
void reflashed_yield_gate(void);

// GC -> CorePlayer
void *reflashed_core_player(void *core) {
  return core ? *(void **)((char *)((AvmCore *)core)->gc + 836) : 0;
}

void reflashed_core_arm(void *core) {
  AvmCore *c = (AvmCore *)core;
  if (c->interrupted == AvmCore::NotInterrupted) {
    c->interrupted = AvmCore::SafepointPoll;
  }
}

AvmCore *reflashed_main_core;
extern int reflashed_poll_left;

// a wait on the main thread that nothing can end (the page called straight into the player): the script ends
// as after a timeout
void reflashed_main_deadlock(void) {
  if (reflashed_main_core) {
    reflashed_main_core->raiseInterrupt(AvmCore::ScriptTimeout);
    reflashed_poll_left = 0;
  }
}
}

// PlayerAvmCore's timer thread (ScriptTimeoutProc) as a look at its deadline. Its fields: 2036 the deadline,
// 2044 a script runs, 2045 the clock stands
uint32_t GetProcessTime();
extern "C" bool
reflashed_timeout_off(AvmCore *) __asm__("_ZN7avmplus13PlayerAvmCore23IsScriptTimeoutDisabledEv");
// milliseconds more than usual (platform/page/page_parameters.c)
extern "C" int reflashed_script_extra;
int reflashed_script_extra;

extern "C" void reflashed_script_timeout(void *core) {
  char *c = (char *)core;
  if (c && c[2044] && !c[2045] &&
      (int64_t)GetProcessTime() > (int64_t) * (uint32_t *)(c + 2036) + reflashed_script_extra &&
      !reflashed_timeout_off((AvmCore *)core)) {
    ((AvmCore *)core)->raiseInterrupt(AvmCore::ScriptTimeout);
  }
}

// (AIR's is weak: native/retarget/weak-symbols.txt)
void AvmCore::handleInterruptToplevel(Toplevel *toplevel, bool canUnwindStack) {
  AvmCore *core = toplevel->core();
  if (core->interrupted == SafepointPoll || core->interrupted == NotInterrupted) {
    if (reflashed_slice_poll()) {
      reflashed_yield_gate();
    }
    InterruptReason reason = core->pending_interrupt != NotInterrupted ? core->pending_interrupt
                                                                       : core->interrupted;
    if (reason == NotInterrupted || reason == SafepointPoll || !canUnwindStack) {
      return;
    }
    core->interrupted = reason == ScriptTimeout ? SafepointPoll : NotInterrupted;
    core->pending_interrupt = NotInterrupted;
    core->interrupt(toplevel, reason);
  }
  InterruptReason reason = core->interrupted;
  core->interrupted = NotInterrupted;
  if (canUnwindStack) {
    core->pending_interrupt = NotInterrupted;
    core->interrupt(toplevel, reason);
  } else {
    core->pending_interrupt = reason;
  }
}

void AvmCore::setStackLimit(uintptr_t p) {
  stack_limit = p;
  if (interrupted == NotInterrupted || interrupted == SafepointPoll) {
    minstack = p;
  }
}

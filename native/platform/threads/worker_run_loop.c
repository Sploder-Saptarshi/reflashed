// The run loop of a worker's thread (CTIsolateRunLoop, on CFRunLoopRun). apple/CoreFoundation/CFRunLoop.m and
// apple/Foundation/RunLoopTimers.m have the timers and sources; the page's own thread needs no loop.
#include "green_threads.h"

void fw_loop_entry(void);
double fw_loop_turn(void);  // runs what is due for this thread; returns when to look again, or -1

void *reflashed_core_player(void *core);  // jit/interrupts.cpp
void CorePlayer_ProcessASyncMessages(void *player, int ms);
void air_orig_notify_loop(void *, void *);

void *pthread_getspecific(unsigned long key);
extern char reflashed_yield_mutex[];
extern unsigned long vmbase_SafepointRecord_m_current[];  // the key of a thread's record
void VMPI_callWithRegistersSaved(void (*)(void *, void *), void *);
void vmbase_SafepointHelper_RecursiveMutex_lockInSafepointGate(void *, void *);

// The first word of the thread's SafepointRecord, if it has one: whether safepoint tasks may take it for
// stopped
static int *safepoint_state(void) {
  return pthread_getspecific(vmbase_SafepointRecord_m_current[0]);
}

enum { UNSAFE = 0, SAFE = 1 };

// Lets the others run, and a safepoint task meanwhile
void reflashed_yield_gate(void) {
  int *state = safepoint_state();
  if (state && *state == UNSAFE) {
    VMPI_callWithRegistersSaved(vmbase_SafepointHelper_RecursiveMutex_lockInSafepointGate,
                                reflashed_yield_mutex);
  } else {
    yield_thread();
  }
}

void reflashed_loop_wake(void *loop) {
  Thread *thread = loop;
  if (thread->loop_idle && !thread->is_ready) {
    wake_thread(thread);
  }
}

void reflashed_loop_stop(void *loop) {
  Thread *thread = loop;
  thread->loop_stopped = 1;
  reflashed_loop_wake(thread);
}

// A message for a player's event queue (MessageChannel, loads, state changes). AIR serves a worker's from the
// main thread's run loop, as the movie's; a worker's ActionScript runs on its own thread here.
void NetworkASync_PlatformNotifyPlayerRunLoop(void *self, void *player) {
  FOR_EACH_THREAD(thread) {
    _Bool is_worker = has_workers && !is_page_thread(thread) && thread->is_used && !thread->is_done;
    if (is_worker && thread->core && reflashed_core_player(thread->core) == player) {
      thread->has_messages = 1;
      reflashed_loop_wake(thread);
      return;
    }
  }

  air_orig_notify_loop(self, player);
}

static void process_messages(Thread *thread) {
  thread->has_messages = 0;
  void *player = reflashed_core_player(thread->core);
  if (player) {
    CorePlayer_ProcessASyncMessages(player, 3600000);
  }
}

// An idle worker holds up nobody's safepoint task. Those run without giving way, so that none is under way
// afterwards
static void idle_until(Thread *thread, double time) {
  int *state = safepoint_state();
  _Bool was_unsafe = state && *state == UNSAFE;
  if (was_unsafe) {
    *state = SAFE;
  }
  if (host_now() < time) {
    thread->loop_idle = 1;
    wait_until(time);
  } else if (is_slice_over()) {
    yield_thread();
  }
  if (was_unsafe) {
    *state = UNSAFE;
  }
}

void reflashed_loop_run(void) {
  Thread *thread = current_thread;
  if (is_page_thread(thread)) {
    return;
  }
  thread->loop_stopped = 0;
  thread->has_messages = 1;
  fw_loop_entry();
  while (!thread->loop_stopped) {
    if (thread->has_messages) {
      process_messages(thread);
      if (thread->loop_stopped) {
        break;
      }
    }
    double next = fw_loop_turn();
    if (!thread->loop_stopped && !thread->has_messages) {
      idle_until(thread, next < 0 ? FOREVER : next);
    }
  }
}

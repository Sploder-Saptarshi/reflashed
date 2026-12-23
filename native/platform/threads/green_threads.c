// Threads for ActionScript Workers. AIR's own code (Aggregate, Isolate) gives each worker a thread with its
// own garbage collector, AvmCore and CTPlayer, which runs here as a green thread: one runs at a time, so that
// memory they share (shareable ByteArrays, the collector's heap) needs no atomics.
//
// A thread has a shadow stack of its own, and a wasm stack of its own through JavaScript Promise Integration:
// host_suspend parks it until the page's scheduler (src/player/host/engine/threads.ts) resumes it. It gives
// up the processor when it waits (for a mutex, a condition, the end of a sleep, or something to do) and every
// few ms, from the safepoint poll at the back edge of a loop (jit/interrupts.cpp), so that a worker that
// computes does not stop the movie.
//
// Once there are workers the page's own thread waits in the same way: the host then calls the player through
// WebAssembly.promising (reflashed_main_may_wait). Without JSPI Worker.isSupported is false.
#include "green_threads.h"

#define EXPORT(name) __attribute__((export_name(name)))

// a thread to run: the host calls reflashed_thread_main(id)
IMPORT("host_thread_new") void host_thread_new(int id);
IMPORT("host_thread_wake") void host_thread_wake(void);  // some thread can go on
IMPORT("host_suspend") void host_suspend(int id);  // returns when the host resumes thread id

void *malloc(size_t);
void free(void *);
void *memset(void *, int, size_t);
uintptr_t rt_stack_high(void);

void *fw_pool_swap(void *top);  // apple/Foundation/NSAutoreleasePool.m: this thread's autorelease pools
void *reflashed_coro_swap(void *coroutine);  // background_threads.c: the coroutine that is running
void fw_loop_drop(void *thread);  // apple/CoreFoundation/CFRunLoop.m
void reflashed_core_arm(void *core);  // jit/interrupts.cpp: its loops poll from now on
void reflashed_script_timeout(void *core);

enum { STACK_SIZE = 1 << 20 };

Thread threads[MAX_THREADS];
Thread *current_thread = threads;
_Bool has_workers;

static unsigned wait_count;

// Which thread runs

static inline void *get_stack_pointer(void) {
  void *pointer;
  __asm__ volatile(".globaltype __stack_pointer, i32\nglobal.get __stack_pointer\nlocal.set %0"
                   : "=r"(pointer));
  return pointer;
}

static inline void set_stack_pointer(void *pointer) {
  __asm__ volatile(".globaltype __stack_pointer, i32\nlocal.get %0\nglobal.set __stack_pointer"
                   :
                   : "r"(pointer)
                   : "memory");
}

static void leave_thread(Thread *thread) {
  thread->autorelease_pool = fw_pool_swap(0);
  thread->coroutine = reflashed_coro_swap(0);
}

static void enter_thread(Thread *thread) {
  fw_pool_swap(thread->autorelease_pool);
  reflashed_coro_swap(thread->coroutine);
  current_thread = thread;
}

void *stack_top(const Thread *thread) {
  return thread->stack ? thread->stack + STACK_SIZE : (void *)rt_stack_high();
}

_Bool reflashed_is_main(void) {
  return is_page_thread(current_thread);
}

// fw_self and fw_main of apple/frameworks.h
void *reflashed_thread_self(void) {
  return current_thread;
}

void *reflashed_thread_mainthread(void) {
  return threads;
}

// its NSThread (apple/Foundation/NSThread.m)
void **reflashed_thread_ns(void) {
  return &current_thread->ns_thread;
}

void reflashed_thread_core(void *core) {
  current_thread->core = core;
}

// Time slices

enum { SLICE = 5, PAGE_SLICE = 10 };  // ms. The page's is longer, for the movie's frames

static double slice_end;

// Safepoint polls until the next look at the clock, which is wanted about once a ms. Compiled code counts it
// down itself
int reflashed_poll_left = 16;
static int polls_per_look = 16;
static double last_look;

static void begin_slice(void) {
  slice_end = host_now() + (is_page_thread(current_thread) ? PAGE_SLICE : SLICE);
  last_look = 0;
}

static void begin_page_slice(void) {
  slice_end = host_now() + PAGE_SLICE;
  if (threads->core) {
    reflashed_core_arm(threads->core);
  }
}

_Bool is_slice_over(void) {
  return host_now() >= slice_end;
}

static int adjust_polls(double ms_between_looks) {
  int most = has_workers ? 256 : 4096;
  if (ms_between_looks > 2) {
    return polls_per_look / 4 + 1;
  }
  if (ms_between_looks > 1) {
    return polls_per_look / 2 + 1;
  }
  if (ms_between_looks < .25 && polls_per_look < most) {
    return polls_per_look * 2;
  }
  return polls_per_look;
}

// From the safepoint poll of ActionScript's loops (jit/interrupts.cpp): whether the thread should let others
// run
_Bool reflashed_slice_poll(void) {
  if (--reflashed_poll_left > 0) {
    return 0;
  }
  double now = host_now();
  if (last_look) {
    polls_per_look = adjust_polls(now - last_look);
  }
  last_look = now;
  reflashed_poll_left = polls_per_look;
  if (is_page_thread(current_thread)) {
    reflashed_script_timeout(current_thread->core);
  }
  return has_workers && can_wait() && now >= slice_end;
}

// Waiting

// The running thread stops here until the scheduler picks it. While a worker is stopped the page runs in the
// state of its own thread, whose shadow stack is unchanged below the point where that thread itself may be
// waiting.
__attribute__((noinline)) static void park(void) {
  Thread *thread = current_thread;
  void *stack_pointer = get_stack_pointer();
  if (!is_page_thread(thread)) {
    leave_thread(thread);
    enter_thread(threads);
    set_stack_pointer(threads->stack_pointer);
  }
  host_suspend(thread->id);
  if (!is_page_thread(thread)) {
    threads->stack_pointer = get_stack_pointer();
    leave_thread(threads);
    set_stack_pointer(stack_pointer);
    enter_thread(thread);
  }
  begin_slice();
}

_Bool can_wait(void) {
  return !is_page_thread(current_thread) || current_thread->may_wait;
}

_Bool wait_until(double time) {
  if (!can_wait()) {
    return 0;
  }
  Thread *thread = current_thread;
  thread->until = time;
  thread->is_ready = 0;
  thread->waits_since = ++wait_count;
  thread->timed_out = 0;
  park();
  thread->condition = thread->mutex = 0;
  thread->joining = 0;
  thread->loop_idle = 0;
  thread->until = 0;
  return 1;
}

void yield_thread(void) {
  if (has_workers && can_wait()) {
    current_thread->is_ready = 1;
    current_thread->waits_since = ++wait_count;
    current_thread->until = FOREVER;
    park();
  }
}

void wake_thread(Thread *thread) {
  if (!thread->is_ready) {
    thread->is_ready = 1;
    host_thread_wake();
  }
}

// What the page's scheduler asks

static _Bool can_be_picked(const Thread *thread) {
  return thread->is_used && !thread->is_done && is_waiting(thread);
}

// The thread that has waited longest among those that can go on, or -1
EXPORT("reflashed_thread_next") int reflashed_thread_next(void) {
  double now = host_now();
  Thread *next = 0;
  FOR_EACH_THREAD(thread) {
    if (!can_be_picked(thread)) {
      continue;
    }
    if (!thread->is_ready && now >= thread->until) {
      thread->is_ready = 1;
      thread->timed_out = 1;
    }
    if (thread->is_ready && (!next || waited_longer(thread, next))) {
      next = thread;
    }
  }

  if (!next) {
    return -1;
  }
  next->waits_since = 0;
  return next->id;
}

// When one can go on: 0 is now, -1 never
EXPORT("reflashed_thread_due") double reflashed_thread_due(void) {
  double due = FOREVER;
  FOR_EACH_THREAD(thread) {
    if (!can_be_picked(thread)) {
      continue;
    }
    if (thread->is_ready) {
      return 0;
    }
    if (thread->until < due) {
      due = thread->until;
    }
  }

  return due < FOREVER ? due : -1;
}

// Says whether the page's thread can wait in the code that the host calls now; returns what it was before
EXPORT("reflashed_main_may_wait") int reflashed_main_may_wait(int may_wait) {
  int before = threads->may_wait;
  threads->may_wait = may_wait;
  if (may_wait && has_workers) {
    begin_page_slice();
  }
  return before;
}

// A thread's life

Thread *new_thread(void *(*function)(void *), void *argument) {
  Thread *thread = threads + 1;
  while (thread < threads + MAX_THREADS && thread->is_used) {
    thread++;
  }
  if (thread == threads + MAX_THREADS || !host_threads()) {
    return 0;
  }
  char *stack = malloc(STACK_SIZE);
  if (!stack) {
    return 0;
  }
  memset(thread, 0, sizeof *thread);
  thread->id = (int)(thread - threads);
  thread->is_used = 1;
  thread->function = function;
  thread->argument = argument;
  thread->stack = stack;
  thread->until = FOREVER;
  if (!has_workers) {
    has_workers = 1;
    threads->is_used = 1;
    begin_page_slice();
  }
  host_thread_new(thread->id);
  return thread;
}

static void finish_thread(Thread *thread) {
  fw_loop_drop(thread);
  free(thread->stack);
  thread->stack = 0;
  thread->is_done = 1;
  FOR_EACH_THREAD(other) {
    if (other->joining == thread) {
      wake_thread(other);
    }
  }

  if (thread->is_detached) {
    thread->is_used = 0;
  }
}

// not inlined: the stack pointer has changed
__attribute__((noinline)) static void run_thread(Thread *thread) {
  thread->result = thread->function(thread->argument);
}

EXPORT("reflashed_thread_main") __attribute__((noinline)) void reflashed_thread_main(int id) {
  Thread *thread = &threads[id];
  threads->stack_pointer = get_stack_pointer();
  leave_thread(threads);
  set_stack_pointer(stack_top(thread));
  enter_thread(thread);
  begin_slice();
  run_thread(thread);
  leave_thread(thread);
  enter_thread(threads);
  set_stack_pointer(threads->stack_pointer);
  finish_thread(thread);
}

// A wasm trap ended the thread: what it held stays locked, as after a crash, but the page goes on in the
// state of its own thread
EXPORT("reflashed_thread_died") void reflashed_thread_died(int id) {
  Thread *thread = &threads[id];
  if (current_thread == thread) {
    leave_thread(thread);
    enter_thread(threads);
    set_stack_pointer(threads->stack_pointer);
  }
  thread->is_done = 1;
}

// Worker.isSupported. Flash Player always says yes; AIR's own test asks for its newest SWF version
_Bool WorkerDomainCommon_IsSupportedImpl(void *self) {
  (void)self;
  return host_threads();
}

_Bool WorkerCommon_IsSupportedImpl(void *self) {
  (void)self;
  return host_threads();
}

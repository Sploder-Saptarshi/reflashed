// The threads of ActionScript Workers (green_threads.c), for pthreads.c and worker_run_loop.c.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"

#define IMPORT(name) __attribute__((import_module("env"), import_name(name)))
IMPORT("host_now") double host_now(void);
IMPORT("host_threads") int host_threads(void);  // whether the browser can (JSPI)

enum { MAX_KEYS = 256, MAX_THREADS = 64 };

#define FOREVER 1e300

typedef struct Thread {
  int id;
  _Bool is_used, is_done, is_detached;
  _Bool may_wait;  // the page's own: whether it was called so that it can (JSPI)
  void *(*function)(void *), *argument, *result;

  char *stack;  // the shadow stack; the page's own has none here
  void *stack_pointer;  // while it does not run, as the next three
  void *autorelease_pool, *coroutine;
  void *core;  // its AvmCore
  void *ns_thread;
  void *values[MAX_KEYS];  // pthread_getspecific

  // While it waits:
  unsigned waits_since;  // counts up with each wait. 0: it runs
  _Bool is_ready;  // it can go on
  double until;
  _Bool timed_out;
  void *condition, *mutex;
  struct Thread *joining;

  // Its run loop
  _Bool loop_stopped, loop_idle, has_messages;
} Thread;

extern Thread threads[MAX_THREADS];  // the first is the page's own
extern Thread *current_thread;

// Whether there has been a worker. Until then every lock is free, and nobody notes who has it
extern _Bool has_workers;

#define FOR_EACH_THREAD(thread) for (Thread *thread = threads; thread < threads + MAX_THREADS; thread++)

static inline _Bool is_page_thread(const Thread *thread) {
  return thread == threads;
}

static inline _Bool is_waiting(const Thread *thread) {
  return thread->waits_since != 0;
}

// Whether a waited longer than b
static inline _Bool waited_longer(const Thread *a, const Thread *b) {
  return (int)(a->waits_since - b->waits_since) < 0;
}

// Lets a thread that waits go on
void wake_thread(Thread *);
// The running thread may be stopped: not while the page has called straight into the player
_Bool can_wait(void);
// Waits for wake_thread or until then. False: it cannot wait
_Bool wait_until(double time);
// Lets the others run
void yield_thread(void);
_Bool is_slice_over(void);

// A new thread, or 0 if there can be no more
Thread *new_thread(void *(*function)(void *), void *argument);
// Its stack's upper end
void *stack_top(const Thread *);

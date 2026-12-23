// Threads for ActionScript Workers: AIR's own Aggregate/Isolate code gives each worker a thread with its own
// GC, AvmCore and CTPlayer, and that thread runs here as a green thread. It has a shadow stack of its own,
// and a wasm stack of its own through JavaScript Promise Integration: host_suspend parks it until the page's
// scheduler (src/player/host/engine/threads.ts) resumes it. One thread runs at a time, so memory shared between
// isolates (shareable ByteArrays, the GC heap) needs no atomics. A thread gives up the processor when it
// waits (mutex, condition, sleep, empty run loop) and, every few ms, from the safepoint poll at the back edge
// of a loop (jit/jit.cpp), so a worker that computes does not stop the movie. The main thread waits the
// same way once there are workers: the host then calls the player through WebAssembly.promising
// (reflashed_main_may_wait). Browsers without JSPI: Worker.isSupported is false.
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"
#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
IMPORT("host_now") double host_now(void);
IMPORT("host_abort") _Noreturn void host_abort(int);
IMPORT("host_threads") int host_threads(void);  // whether the browser can (JSPI)
// a thread to run: the host calls reflashed_thread_main(id)
IMPORT("host_thread_new") void host_thread_new(int id);
IMPORT("host_thread_wake") void host_thread_wake(void);  // some thread can go on
IMPORT("host_suspend") void host_suspend(int id);  // returns when the host resumes thread id
void *malloc(size_t);
void free(void *);
void *memset(void *, int, size_t);
void *calloc(size_t, size_t);
void *fw_pool_swap(void *top);  // apple/NSObject.m: this thread's autorelease pools
void *reflashed_coro_swap(void *co);  // threads.c: the coroutine that is running
uintptr_t rt_stack_high(void);

enum { KEYS = 256, MAXT = 64, STACK = 1 << 20, SLICE = 5 };

typedef struct T {
  int id, used, started, done, ready, detached, may_wait;
  void *(*fn)(void *), *arg, *result;
  char *stack;
  void *sp, *pool, *co, *core, *ns;
  // what it waits for
  void *cond, *mutex;
  struct T *joining;
  double until;
  int timedout;
  unsigned since;
  _Bool loop_stop, idle, async;
  void *tls[KEYS];
} T;

static T threads[MAXT];  // 0: the page's own thread
static T *me = threads;
static unsigned tls_next = 1, stamp;
// a thread was made: until then every lock is free and stays unrecorded
static int active;
static double slice_end;
static int polls = 16;
static double poll_at;
// safepoint polls until the next look at the clock; compiled code counts it down itself
int reflashed_poll_left = 16;

static inline void *sp_get(void) {
  void *p;
  __asm__ volatile("global.get __stack_pointer\nlocal.set %0" : "=r"(p));
  return p;
}

static inline void sp_set(void *p) {
  __asm__ volatile("local.get %0\nglobal.set __stack_pointer" : : "r"(p) : "memory");
}

_Bool reflashed_is_main(void) {
  return me == threads;
}

// the run loop's key (apple/CF.m): 0-th is the main one
void *reflashed_thread_self(void) {
  return me;
}

void *reflashed_thread_mainthread(void) {
  return threads;
}

// its NSThread (Foundation.m)
void **reflashed_thread_ns(void) {
  return &me->ns;
}

void reflashed_thread_core(void *core) {
  me->core = core;
}

static void leave(T *t) {
  t->pool = fw_pool_swap(0);
  t->co = reflashed_coro_swap(0);
}

static void enter(T *t) {
  fw_pool_swap(t->pool);
  reflashed_coro_swap(t->co);
  me = t;
}

// a thread goes on: the page's own gets longer slices, for the movie's frames
static void begin(void) {
  slice_end = host_now() + (me == threads ? 2 * SLICE : SLICE);
  poll_at = 0;
}

// The running thread stops here until the scheduler picks it. While a worker is stopped the page runs in the
// main thread's state, whose shadow stack is unchanged below the point where the main thread itself may be
// waiting.
__attribute__((noinline)) static void park(void) {
  T *t = me;
  void *sp = sp_get();
  if (t != threads) {
    leave(t);
    enter(threads);
    sp_set(threads->sp);
  }
  host_suspend(t->id);
  if (t != threads) {
    threads->sp = sp_get();
    leave(threads);
    sp_set(sp);
    enter(t);
  }
  begin();
}

static _Bool may_wait(void) {
  return me != threads || me->may_wait;
}

// waits for a wake or until `until`; false: it can't (the page called straight into the player)
static _Bool block(double until) {
  if (!may_wait()) {
    return 0;
  }
  me->until = until;
  me->ready = 0;
  me->since = ++stamp;
  me->timedout = 0;
  park();
  me->cond = me->mutex = 0;
  me->joining = 0;
  me->idle = 0;
  me->until = 0;
  return 1;
}

static void yield_now(void) {
  if (active && may_wait()) {
    me->ready = 1;
    me->since = ++stamp;
    me->until = 1e300;
    park();
  }
}

static void wake(T *t) {
  if (!t->ready) {
    t->ready = 1;
    host_thread_wake();
  }
}

// ---- the scheduler's side
#define EXPORT(n) __attribute__((export_name(n)))

// the thread that has waited longest among those that can go on; -1: none, then reflashed_thread_due says
// when one can
EXPORT("reflashed_thread_next") int reflashed_thread_next(void) {
  double now = host_now();
  T *best = 0;
  for (T *t = threads; t < threads + MAXT; t++) {
    if (!t->used || t->done || !t->since) {
      continue;
    }
    if (!t->ready && now >= t->until) {
      t->ready = 1;
      t->timedout = 1;
    }
    if (t->ready && (!best || (int)(t->since - best->since) < 0)) {
      best = t;
    }
  }
  if (!best) {
    return -1;
  }
  best->since = 0;
  return best->id;
}

EXPORT("reflashed_thread_due") double reflashed_thread_due(void) {
  double d = 1e300;
  for (T *t = threads; t < threads + MAXT; t++) {
    if (t->used && !t->done && t->since) {
      if (t->ready) {
        return 0;
      }
      if (t->until < d) {
        d = t->until;
      }
    }
  }
  return d < 1e300 ? d : -1;
}

void reflashed_core_arm(void *core);  // jit/jit.cpp

// whether the main thread can wait in the code the host calls now; its old answer
EXPORT("reflashed_main_may_wait") int reflashed_main_may_wait(int on) {
  int was = threads->may_wait;
  threads->may_wait = on;
  if (on && active) {
    slice_end = host_now() + 2 * SLICE;
    if (threads->core) {
      reflashed_core_arm(threads->core);
    }
  }
  return was;
}

void fw_loop_drop(void *t);

static void finish(T *t) {
  fw_loop_drop(t);
  free(t->stack);
  t->stack = 0;
  t->done = 1;
  for (T *o = threads; o < threads + MAXT; o++) {
    if (o->joining == t) {
      wake(o);
    }
  }
  if (t->detached) {
    t->used = 0;
  }
}

__attribute__((noinline)) static void body(T *t) {
  t->result = t->fn(t->arg);
}

EXPORT("reflashed_thread_main") __attribute__((noinline)) void reflashed_thread_main(int id) {
  T *t = &threads[id];
  threads->sp = sp_get();
  leave(threads);
  sp_set(t->stack + STACK);
  enter(t);
  begin();
  body(t);
  leave(t);
  enter(threads);
  sp_set(threads->sp);
  finish(t);
}

// a thread died of a wasm trap: what it held stays locked, as after a crash, but the page goes on in the main
// thread's state
EXPORT("reflashed_thread_died") void reflashed_thread_died(int id) {
  T *t = &threads[id];
  if (me == t) {
    leave(t);
    enter(threads);
    sp_set(threads->sp);
  }
  t->done = 1;
}

// ---- slices: called from the safepoint poll of ActionScript loops (jit/jit.cpp); true when the thread
// should give way
void reflashed_script_timeout(void *core);

_Bool reflashed_slice_poll(void) {
  if (--reflashed_poll_left > 0) {
    return 0;
  }
  double now = host_now();
  // about one look at the clock per ms
  if (poll_at) {
    double d = now - poll_at;
    polls = d > 2                                      ? polls / 4 + 1
            : d > 1                                    ? polls / 2 + 1
            : d < .25 && polls < (active ? 256 : 4096) ? polls * 2
                                                       : polls;
  }
  poll_at = now;
  reflashed_poll_left = polls;
  if (me == threads) {
    reflashed_script_timeout(me->core);
  }
  return active && may_wait() && now >= slice_end;
}

// ---- pthreads
#define OWNER(m) (((T **)(m))[2])
#define COUNT(m) (((int *)(m))[3])
IMPORT("host_thread_create") int host_thread_create(void *(*f)(void *), void *arg);
void *vmbase_VMThread_startInternal(void *);

// Worker.isSupported: Flash Player always says yes; AIR's own test asks for its newest SWF version
_Bool WorkerDomainCommon_IsSupportedImpl(void *self) {
  (void)self;
  return host_threads();
}

_Bool WorkerCommon_IsSupportedImpl(void *self) {
  (void)self;
  return host_threads();
}

void *pthread_self(void) {
  return me;
}

int pthread_key_create(unsigned long *k, void (*d)(void *)) {
  (void)d;
  if (tls_next >= KEYS) {
    return 12;
  }
  *k = tls_next++;
  return 0;
}

int pthread_key_delete(unsigned long k) {
  for (T *t = threads; t < threads + MAXT; t++) {
    t->tls[k & 255] = 0;
  }
  return 0;
}

void *pthread_getspecific(unsigned long k) {
  return me->tls[k & 255];
}

int pthread_setspecific(unsigned long k, const void *v) {
  me->tls[k & 255] = (void *)v;
  return 0;
}

void *pthread_get_stackaddr_np(void *t) {
  return t == threads || !((T *)t)->stack ? (void *)rt_stack_high() : ((T *)t)->stack + STACK;
}

int pthread_mutexattr_init(void *a) {
  (void)a;
  return 0;
}

int pthread_mutexattr_settype(void *a, int t) {
  (void)a;
  (void)t;
  return 0;
}

int pthread_mutex_init(void *m, const void *a) {
  (void)a;
  OWNER(m) = 0;
  COUNT(m) = 0;
  return 0;
}

int pthread_mutex_destroy(void *m) {
  (void)m;
  return 0;
}

// locking it from a safepoint gate (SafepointHelper_RecursiveMutex) means: let the others run
char reflashed_yield_mutex[64];

int pthread_mutex_trylock(void *m) {
  if (!active) {
    return 0;
  }
  if (OWNER(m) && OWNER(m) != me) {
    return 16;
  }
  OWNER(m) = me;
  COUNT(m)++;
  return 0;
}

int pthread_mutex_lock(void *m) {
  if (!active) {
    return 0;
  }
  if (m == reflashed_yield_mutex) {
    yield_now();
    return 0;
  }
  while (OWNER(m) && OWNER(m) != me) {
    me->mutex = m;
    if (!block(1e300)) {
      me->mutex = 0;
      break;
    }
  }
  if (OWNER(m) != me) {
    OWNER(m) = me;
    COUNT(m) = 0;
  }
  COUNT(m)++;
  return 0;
}

static void release(void *m) {
  OWNER(m) = 0;
  COUNT(m) = 0;
  for (T *t = threads; t < threads + MAXT; t++) {
    if (t->mutex == m && t->since) {
      wake(t);
    }
  }
}

int pthread_mutex_unlock(void *m) {
  if (active && OWNER(m) == me && --COUNT(m) <= 0) {
    release(m);
  }
  return 0;
}

int pthread_cond_init(void *c, const void *a) {
  (void)c;
  (void)a;
  return 0;
}

int _pthread_cond_init(void *c, const void *a) __attribute__((alias("pthread_cond_init")));

int pthread_cond_destroy(void *c) {
  (void)c;
  return 0;
}

int pthread_cond_signal(void *c) {
  T *first = 0;
  if (active) {
    for (T *t = threads; t < threads + MAXT; t++) {
      if (t->cond == c && !t->ready && (!first || (int)(t->since - first->since) < 0)) {
        first = t;
      }
    }
  }
  if (first) {
    first->cond = 0;
    wake(first);
  }
  return 0;
}

int pthread_cond_broadcast(void *c) {
  if (active) {
    for (T *t = threads; t < threads + MAXT; t++) {
      if (t->cond == c) {
        t->cond = 0;
        wake(t);
      }
    }
  }
  return 0;
}

void reflashed_main_deadlock(void);  // jit/jit.cpp: ends the script as after a timeout

static int cond_wait(void *c, void *m, double until) {
  if (!may_wait() || !active) {
    if (until >= 1e300) {
      reflashed_main_deadlock();
    }
    return 60;
  }
  T *owner = OWNER(m);
  int n = COUNT(m);
  if (owner == me) {
    release(m);
  }
  me->cond = c;
  block(until);
  int out = me->timedout;
  pthread_mutex_lock(m);
  if (owner == me) {
    COUNT(m) = n;
  }
  return out ? 60 : 0;
}

int pthread_cond_wait(void *c, void *m) {
  cond_wait(c, m, 1e300);
  return 0;
}

int _pthread_cond_wait(void *c, void *m) __attribute__((alias("pthread_cond_wait")));

typedef struct {
  int32_t sec, nsec;
} ts_t;

int pthread_cond_timedwait_relative_np(void *c, void *m, const ts_t *t) {
  return cond_wait(c, m, host_now() + t->sec * 1e3 + t->nsec / 1e6);
}

int gettimeofday(void *, void *);

int _pthread_cond_timedwait(void *c, void *m, const ts_t *t) {
  int32_t tv[2] = {0, 0};
  gettimeofday(tv, 0);
  double ms = (double)(t->sec - tv[0]) * 1e3 + t->nsec / 1e6 - tv[1] / 1e3;
  return cond_wait(c, m, host_now() + (ms > 0 ? ms : 0));
}

int reflashed_thread_ok; /* threads.c runs this one as a coroutine */

int pthread_create(T **out, const void *a, void *(*f)(void *), void *arg) {
  (void)a;
  if (reflashed_thread_ok) {
    return 0;
  }
  // helpers that the code does without
  if (f != vmbase_VMThread_startInternal) {
    return host_thread_create(f, arg);
  }
  T *t = 0;
  for (T *k = threads + 1; k < threads + MAXT && !t; k++) {
    if (!k->used) {
      t = k;
    }
  }
  char *stack = t && host_threads() ? malloc(STACK) : 0;
  if (!stack) {
    return 35;
  }
  memset(t, 0, sizeof *t);
  t->id = (int)(t - threads);
  t->used = 1;
  t->fn = f;
  t->arg = arg;
  t->stack = stack;
  t->until = 1e300;
  if (!active) {
    active = 1;
    threads->used = 1;
    slice_end = host_now() + 2 * SLICE;
    if (threads->core) {
      reflashed_core_arm(threads->core);
    }
  }
  if (out) {
    *out = t;
  }
  host_thread_new(t->id);
  return 0;
}

int pthread_join(T *t, void **r) {
  if (!t || !t->used) {
    return 3;
  }
  while (!t->done) {
    me->joining = t;
    if (!block(1e300)) {
      me->joining = 0;
      return 35;
    }
  }
  if (r) {
    *r = t->result;
  }
  t->used = 0;
  return 0;
}

int _pthread_join(T *t, void **r) __attribute__((alias("pthread_join")));

int pthread_detach(T *t) {
  if (t && t != threads) {
    t->detached = 1;
    if (t->done) {
      t->used = 0;
    }
  }
  return 0;
}

void pthread_exit(void *r) {
  (void)r;
  host_abort(4);
}

int pthread_attr_init(void *a) {
  (void)a;
  return 0;
}

int pthread_attr_destroy(void *a) {
  (void)a;
  return 0;
}

int pthread_attr_getstacksize(const void *a, size_t *s) {
  (void)a;
  *s = STACK;
  return 0;
}

int pthread_attr_setstacksize(void *a, size_t s) {
  (void)a;
  (void)s;
  return 0;
}

int pthread_attr_getguardsize(const void *a, size_t *s) {
  (void)a;
  *s = 4096;
  return 0;
}

int pthread_attr_setguardsize(void *a, size_t s) {
  (void)a;
  (void)s;
  return 0;
}

// a sleep on the main thread returns at once, as before there were workers, unless it can let them run
static void nap(double ms) {
  if (active && may_wait()) {
    block(host_now() + ms);
  }
}

int nanosleep(const ts_t *a, void *b) {
  (void)b;
  if (a) {
    nap(a->sec * 1e3 + a->nsec / 1e6);
  }
  return 0;
}

int _nanosleep(const ts_t *a, void *b) __attribute__((alias("nanosleep")));

int usleep(unsigned us) {
  nap(us / 1e3);
  return 0;
}

int _usleep(unsigned us) __attribute__((alias("usleep")));

int sched_yield(void) {
  yield_now();
  return 0;
}

// ---- the run loop of a worker (CTIsolateRunLoop on CFRunLoopRun; apple/CF.m runs the timers and sources)
void fw_loop_entry(void);
void fw_loop_drop(void *t);
// NSObject.m: runs what is due for this thread; when to look again (ms), or -1
double fw_loop_turn(void);
extern void *vmbase_SafepointRecord_m_current[2];
void VMPI_callWithRegistersSaved(void (*)(void *, void *), void *);
void vmbase_SafepointHelper_RecursiveMutex_lockInSafepointGate(void *, void *);

void reflashed_yield_gate(void) {  // let the others run; a safepoint task may run meanwhile
  int *rec = pthread_getspecific(*(unsigned long *)vmbase_SafepointRecord_m_current);
  if (rec && !*rec) {
    VMPI_callWithRegistersSaved(vmbase_SafepointHelper_RecursiveMutex_lockInSafepointGate,
                                reflashed_yield_mutex);
  } else {
    yield_now();
  }
}

void reflashed_loop_wake(void *t_) {
  T *t = t_;
  if (t->idle && !t->ready) {
    wake(t);
  }
}

void reflashed_loop_stop(void *t_) {
  T *t = t_;
  t->loop_stop = 1;
  reflashed_loop_wake(t);
}

// A message for a player's event queue (MessageChannel, loads, state changes). AIR serves the movie's from
// its run loop and a worker's on the main thread too; ActionScript of a worker runs on its own thread here.
// jit/jit.cpp
void CorePlayer_ProcessASyncMessages(void *player, int ms);
void *reflashed_core_player(void *core);
void air_orig_notify_loop(void *, void *);

void NetworkASync_PlatformNotifyPlayerRunLoop(void *self, void *player) {
  for (T *t = threads + 1; active && t < threads + MAXT; t++) {
    if (t->used && !t->done && t->core && reflashed_core_player(t->core) == player) {
      t->async = 1;
      reflashed_loop_wake(t);
      return;
    }
  }
  air_orig_notify_loop(self, player);
}

void reflashed_loop_run(void) {
  T *t = me;
  if (t == threads) {
    return;
  }
  t->loop_stop = 0;
  t->async = 1;
  fw_loop_entry();
  while (!t->loop_stop) {
    if (t->async) {
      t->async = 0;
      void *p = reflashed_core_player(t->core);
      if (p) {
        CorePlayer_ProcessASyncMessages(p, 3600000);
      }
      if (t->loop_stop) {
        break;
      }
    }
    double at = fw_loop_turn();
    if (t->loop_stop) {
      break;
    }
    if (t->async) {
      continue;
    }
    if (at < 0) {
      at = 1e300;
    }
    int *rec = pthread_getspecific(*(unsigned long *)vmbase_SafepointRecord_m_current), was = rec ? *rec : 1;
    if (!was) {
      *rec = 1;  // SP_SAFE: an idle worker holds up nobody's safepoint task
    }
    if (host_now() < at) {
      t->idle = 1;
      block(at);
    } else if (host_now() >= slice_end) {
      yield_now();
    }
    // tasks run without giving way, so none is under way now
    if (!was) {
      *rec = 0;
    }
  }
}

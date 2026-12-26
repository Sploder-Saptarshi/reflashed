// The parts of pthreads that AIR uses, and sleeping. Threads are those of green_threads.c, and the helpers
// (helpers.h), which only need to be told apart and locked out.
#include "green_threads.h"
#include "helpers.h"

IMPORT("host_abort") _Noreturn void host_abort(int);
IMPORT("host_thread_create") int host_thread_create(void *(*function)(void *), void *argument);

enum { NO_SUCH_THREAD = 3, OUT_OF_MEMORY = 12, BUSY = 16, TRY_AGAIN = 35, TIMED_OUT = 60 };  // iOS's errno

typedef struct {
  int32_t seconds, nanoseconds;
} TimeSpec;

static double milliseconds(const TimeSpec *time) {
  return time->seconds * 1e3 + time->nanoseconds / 1e6;
}

// Threads

void *vmbase_VMThread_startInternal(void *);

int reflashed_thread_ok;  // background_threads.c runs this one as a coroutine

int pthread_create(Thread **created, const void *attributes, void *(*function)(void *), void *argument) {
  (void)attributes;
  if (reflashed_thread_ok) {
    return 0;
  }
  // helpers that the code does without
  if (function != vmbase_VMThread_startInternal) {
    return host_thread_create(function, argument);
  }
  Thread *thread = new_thread(function, argument);
  if (!thread) {
    return TRY_AGAIN;
  }
  if (created) {
    *created = thread;
  }
  return 0;
}

int pthread_join(Thread *thread, void **result) {
  if (!thread || !thread->is_used) {
    return NO_SUCH_THREAD;
  }
  while (!thread->is_done) {
    current_thread->joining = thread;
    if (!wait_until(FOREVER)) {
      current_thread->joining = 0;
      return TRY_AGAIN;
    }
  }
  if (result) {
    *result = thread->result;
  }
  thread->is_used = 0;
  return 0;
}

int _pthread_join(Thread *thread, void **result) __attribute__((alias("pthread_join")));

int pthread_detach(Thread *thread) {
  if (thread && !is_page_thread(thread)) {
    thread->is_detached = 1;
    if (thread->is_done) {
      thread->is_used = 0;
    }
  }
  return 0;
}

void pthread_exit(void *result) {
  (void)result;
  host_abort(4);
}

int pthread_attr_init(void *attributes) {
  (void)attributes;
  return 0;
}

int pthread_attr_setstacksize(void *attributes, size_t size) {
  (void)attributes;
  (void)size;
  return 0;
}

#ifdef REFLASHED_THREADS
static Thread helpers[MOST_HELPERS];

static inline Thread *running_thread(void) {
  int helper = jobs_in_flight ? helper_index() : 0;
  return helper ? &helpers[helper - 1] : current_thread;
}
#else
static inline Thread *running_thread(void) {
  return current_thread;
}
#endif

static inline _Bool is_helper(void) {
  return running_thread() != current_thread;
}

void *pthread_self(void) {
  return running_thread();
}

void *pthread_get_stackaddr_np(void *thread) {
  return stack_top(thread);
}

// Values of a thread

static unsigned next_key = 1;

int pthread_key_create(unsigned long *key, void (*destructor)(void *)) {
  (void)destructor;
  if (next_key >= MAX_KEYS) {
    return OUT_OF_MEMORY;
  }
  *key = next_key++;
  return 0;
}

int pthread_key_delete(unsigned long key) {
  FOR_EACH_THREAD(thread) {
    thread->values[key % MAX_KEYS] = 0;
  }

  return 0;
}

void *pthread_getspecific(unsigned long key) {
  return running_thread()->values[key % MAX_KEYS];
}

int pthread_setspecific(unsigned long key, const void *value) {
  running_thread()->values[key % MAX_KEYS] = (void *)value;
  return 0;
}

// Mutexes, all of them recursive

typedef struct {
  int signature;  // of iOS, in those that are initialised statically
  volatile int32_t helper_lock;  // while helpers have work: whose it is, as in helpers.h
  Thread *owner;
  int count;
  int helper_count;
} Mutex;

#ifdef REFLASHED_THREADS

static void lock_out_helpers(Mutex *mutex) {
  if (jobs_in_flight) {
    if (mutex->helper_lock != lock_owner()) {
      lock_word(&mutex->helper_lock);
      mutex->helper_count = 0;
    }
    mutex->helper_count++;
  }
}

static _Bool try_to_lock_out_helpers(Mutex *mutex) {
  int32_t free = 0;
  if (jobs_in_flight) {
    if (mutex->helper_lock != lock_owner()) {
      if (!__atomic_compare_exchange_n(&mutex->helper_lock, &free, lock_owner(), 0, __ATOMIC_SEQ_CST,
                                       __ATOMIC_SEQ_CST)) {
        return 0;
      }
      mutex->helper_count = 0;
    }
    mutex->helper_count++;
  }
  return 1;
}

// It may have been locked before the helpers had work, or the work be over
static void let_helpers_in(Mutex *mutex) {
  if (mutex->helper_lock && mutex->helper_lock == lock_owner() && --mutex->helper_count <= 0) {
    unlock_word(&mutex->helper_lock);
  }
}

#else
static inline void lock_out_helpers(Mutex *mutex) {
  (void)mutex;
}

static inline _Bool try_to_lock_out_helpers(Mutex *mutex) {
  (void)mutex;
  return 1;
}

static inline void let_helpers_in(Mutex *mutex) {
  (void)mutex;
}
#endif

// Locking it from a safepoint gate (SafepointHelper_RecursiveMutex) means: let the others run
char reflashed_yield_mutex[64];

int pthread_mutexattr_init(void *attributes) {
  (void)attributes;
  return 0;
}

int pthread_mutexattr_settype(void *attributes, int type) {
  (void)attributes;
  (void)type;
  return 0;
}

int pthread_mutex_init(Mutex *mutex, const void *attributes) {
  (void)attributes;
#ifdef REFLASHED_THREADS
  mutex->helper_lock = 0;
#endif
  mutex->owner = 0;
  mutex->count = 0;
  return 0;
}

int pthread_mutex_destroy(Mutex *mutex) {
  (void)mutex;
  return 0;
}

int pthread_mutex_trylock(Mutex *mutex) {
  if (!try_to_lock_out_helpers(mutex)) {
    return BUSY;
  }
  if (!has_workers || is_helper()) {
    return 0;
  }
  if (mutex->owner && mutex->owner != current_thread) {
    let_helpers_in(mutex);
    return BUSY;
  }
  mutex->owner = current_thread;
  mutex->count++;
  return 0;
}

int pthread_mutex_lock(Mutex *mutex) {
  lock_out_helpers(mutex);
  if (!has_workers || is_helper()) {
    return 0;
  }
  if ((char *)mutex == reflashed_yield_mutex) {
    yield_thread();
    return 0;
  }
  while (mutex->owner && mutex->owner != current_thread) {
    current_thread->mutex = mutex;
    if (!wait_until(FOREVER)) {
      current_thread->mutex = 0;
      break;
    }
  }
  if (mutex->owner != current_thread) {
    mutex->owner = current_thread;
    mutex->count = 0;
  }
  mutex->count++;
  return 0;
}

static void release_mutex(Mutex *mutex) {
  mutex->owner = 0;
  mutex->count = 0;
  FOR_EACH_THREAD(thread) {
    if (thread->mutex == mutex && is_waiting(thread)) {
      wake_thread(thread);
    }
  }
}

int pthread_mutex_unlock(Mutex *mutex) {
  let_helpers_in(mutex);
  if (has_workers && !is_helper() && mutex->owner == current_thread && --mutex->count <= 0) {
    release_mutex(mutex);
  }
  return 0;
}

// Conditions

void reflashed_main_deadlock(void);  // jit/interrupts.cpp: ends the script as after a timeout

int pthread_cond_init(void *condition, const void *attributes) {
  (void)condition;
  (void)attributes;
  return 0;
}

int _pthread_cond_init(void *condition, const void *attributes) __attribute__((alias("pthread_cond_init")));

int pthread_cond_destroy(void *condition) {
  (void)condition;
  return 0;
}

int pthread_cond_signal(void *condition) {
  Thread *first = 0;
  if (has_workers) {
    FOR_EACH_THREAD(thread) {
      if (thread->condition == condition && !thread->is_ready && (!first || waited_longer(thread, first))) {
        first = thread;
      }
    }
  }

  if (first) {
    first->condition = 0;
    wake_thread(first);
  }
  return 0;
}

int pthread_cond_broadcast(void *condition) {
  if (has_workers) {
    FOR_EACH_THREAD(thread) {
      if (thread->condition == condition) {
        thread->condition = 0;
        wake_thread(thread);
      }
    }
  }

  return 0;
}

static int wait_for_condition(void *condition, Mutex *mutex, double until) {
  if (!can_wait() || !has_workers) {
    if (until >= FOREVER) {
      reflashed_main_deadlock();
    }
    return TIMED_OUT;
  }
  _Bool is_owner = mutex->owner == current_thread;
  int count = mutex->count;
  if (is_owner) {
    release_mutex(mutex);
  }
  current_thread->condition = condition;
  wait_until(until);
  _Bool timed_out = current_thread->timed_out;
  pthread_mutex_lock(mutex);
  if (is_owner) {
    mutex->count = count;
  }
  return timed_out ? TIMED_OUT : 0;
}

int pthread_cond_wait(void *condition, Mutex *mutex) {
  wait_for_condition(condition, mutex, FOREVER);
  return 0;
}

int _pthread_cond_wait(void *condition, Mutex *mutex) __attribute__((alias("pthread_cond_wait")));

int pthread_cond_timedwait_relative_np(void *condition, Mutex *mutex, const TimeSpec *time) {
  return wait_for_condition(condition, mutex, host_now() + milliseconds(time));
}

// Sleeping

// On the page's thread it is over at once, as before there were workers, unless it can let them run
static void sleep_for(double ms) {
  if (has_workers && can_wait()) {
    wait_until(host_now() + ms);
  }
}

int nanosleep(const TimeSpec *time, void *rest) {
  (void)rest;
  if (time) {
    sleep_for(milliseconds(time));
  }
  return 0;
}

int _nanosleep(const TimeSpec *time, void *rest) __attribute__((alias("nanosleep")));

int usleep(unsigned microseconds) {
  sleep_for(microseconds / 1e3);
  return 0;
}

int _usleep(unsigned microseconds) __attribute__((alias("usleep")));

int sched_yield(void) {
  yield_thread();
  return 0;
}

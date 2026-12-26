// <libkern/OSAtomic.h>. Workers take turns on one thread, so nothing here has to be atomic but while helper
// threads have work (platform/threads/helpers.h).
#include "../platform/threads/helpers.h"
#include "c-library.h"

#ifdef REFLASHED_THREADS
#  define ADD(p, n) (jobs_in_flight ? __atomic_add_fetch(p, n, __ATOMIC_SEQ_CST) : (*(p) += (n)))
#else
#  define ADD(p, n) (*(p) += (n))
#endif

int32_t OSAtomicIncrement32(volatile int32_t *p) {
  return ADD(p, 1);
}

int32_t OSAtomicDecrement32(volatile int32_t *p) {
  return ADD(p, -1);
}

int32_t OSAtomicIncrement32Barrier(volatile int32_t *p) {
  return ADD(p, 1);
}

int32_t OSAtomicDecrement32Barrier(volatile int32_t *p) {
  return ADD(p, -1);
}

_Bool OSAtomicCompareAndSwap32Barrier(int32_t o, int32_t n, volatile int32_t *p) {
#ifdef REFLASHED_THREADS
  if (jobs_in_flight) {
    return __atomic_compare_exchange_n(p, &o, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
  }
#endif
  if (*p == o) {
    *p = n;
    return 1;
  }
  return 0;
}

void OSMemoryBarrier(void) {
#ifdef REFLASHED_THREADS
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

void OSSpinLockLock(volatile int32_t *l) {
#ifdef REFLASHED_THREADS
  if (jobs_in_flight) {
    lock_word(l);
    return;
  }
#endif
  *l = 1;
}

_Bool OSSpinLockTry(volatile int32_t *l) {
#ifdef REFLASHED_THREADS
  if (jobs_in_flight) {
    int32_t free = 0;
    return __atomic_compare_exchange_n(l, &free, lock_owner(), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
  }
#endif
  if (*l) {
    return 0;
  }
  *l = 1;
  return 1;
}

void OSSpinLockUnlock(volatile int32_t *l) {
#ifdef REFLASHED_THREADS
  if (jobs_in_flight) {
    unlock_word(l);
    return;
  }
#endif
  *l = 0;
}

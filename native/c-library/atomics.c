// <libkern/OSAtomic.h>. Workers take turns on one thread, so nothing here has to be atomic.
#include "c-library.h"

int32_t OSAtomicIncrement32(volatile int32_t *p) {
  return ++*p;
}

int32_t OSAtomicDecrement32(volatile int32_t *p) {
  return --*p;
}

int32_t OSAtomicIncrement32Barrier(volatile int32_t *p) {
  return ++*p;
}

int32_t OSAtomicDecrement32Barrier(volatile int32_t *p) {
  return --*p;
}

_Bool OSAtomicCompareAndSwap32Barrier(int32_t o, int32_t n, volatile int32_t *p) {
  if (*p == o) {
    *p = n;
    return 1;
  }
  return 0;
}

void OSMemoryBarrier(void) {}

void OSSpinLockLock(volatile int32_t *l) {
  *l = 1;
}

_Bool OSSpinLockTry(volatile int32_t *l) {
  if (*l) {
    return 0;
  }
  *l = 1;
  return 1;
}

void OSSpinLockUnlock(volatile int32_t *l) {
  *l = 0;
}

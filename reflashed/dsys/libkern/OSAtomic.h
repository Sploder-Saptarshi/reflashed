#pragma once
#include "../_d.h"
#include <stdbool.h>
_D_BEGIN
typedef int32_t OSSpinLock;
#define OS_SPINLOCK_INIT 0
int32_t OSAtomicIncrement32(volatile int32_t *);
int32_t OSAtomicDecrement32(volatile int32_t *);
int32_t OSAtomicIncrement32Barrier(volatile int32_t *);
int32_t OSAtomicDecrement32Barrier(volatile int32_t *);
bool OSAtomicCompareAndSwap32Barrier(int32_t, int32_t, volatile int32_t *);
bool OSAtomicCompareAndSwap32(int32_t, int32_t, volatile int32_t *);
bool OSAtomicCompareAndSwapPtrBarrier(void *, void *, void *volatile *);
int32_t OSAtomicAdd32Barrier(int32_t, volatile int32_t *);
int32_t OSAtomicAdd32(int32_t, volatile int32_t *);
void OSMemoryBarrier(void);
void OSSpinLockLock(volatile OSSpinLock *);
bool OSSpinLockTry(volatile OSSpinLock *);
void OSSpinLockUnlock(volatile OSSpinLock *);
int32_t OSAtomicOr32Barrier(uint32_t, volatile uint32_t *);
int32_t OSAtomicAnd32Barrier(uint32_t, volatile uint32_t *);
_D_END

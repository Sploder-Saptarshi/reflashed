// The helper threads of reflashed_mt.wasm (native/build/threads.sh): web workers with the same module on the
// same memory. They run AIR's own background jobs, which paint a band of the picture or filter a band of a
// bitmap, while the page's thread does one itself and then waits (helpers.c). Everything else has one thread.
//
// So another thread can only be in this code between a job's start and its end. jobs_in_flight says that:
// only the page's thread writes it, and it is 0 for all of ActionScript, where a lock then costs one
// comparison.
//
// In the other builds there are no helpers, and all of this is nothing.
#pragma once
#include <stdint.h>

enum { MOST_HELPERS = 7, HELPER_STACK = 1 << 20 };

// Work on `rows` rows that do not depend on each other: work(context, first, end) for all of them, by several
// threads when there are enough pixels. Each part but the last has a multiple of `multiple` rows.
typedef void RowsWork(void *context, uint32_t first, uint32_t end);

#ifdef REFLASHED_THREADS

extern int jobs_in_flight;
extern uintptr_t helper_stacks;  // one block, a helper's after the other's. 0: none

// 0 on the page's thread, workers of ActionScript included, else 1 and up: whose stack this is
static inline int helper_index(void) {
  uintptr_t stack;
  __asm__(".globaltype __stack_pointer, i32\nglobal.get __stack_pointer\nlocal.set %0" : "=r"(stack));
  uintptr_t index = (stack - helper_stacks - 1) / HELPER_STACK;
  return index < MOST_HELPERS ? (int)index + 1 : 0;
}

#  define THREAD_COUNT (MOST_HELPERS + 1)

// Waits a moment for `*word`, which another thread is about to change from `value`
void pause_while(volatile int32_t *word, int32_t value);

// The lock's owner is in it: 1 for the page's thread, then the helpers
static inline int32_t lock_owner(void) {
  return helper_index() + 1;
}

static inline void lock_word(volatile int32_t *lock) {
  const int32_t self = lock_owner();
  for (int32_t owner = 0;
       !__atomic_compare_exchange_n(lock, &owner, self, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); owner = 0) {
    // As without threads: who has it already goes on
    if (owner == self) {
      return;
    }
    pause_while(lock, owner);
  }
}

static inline void unlock_word(volatile int32_t *lock) {
  __atomic_store_n(lock, 0, __ATOMIC_SEQ_CST);
}

void in_bands(RowsWork *work, void *context, uint32_t rows, uint32_t multiple, uint64_t pixels);

// With the page's own; 1 if there are no helpers
int reflashed_processors(void);

#else

enum { THREAD_COUNT = 1 };

static inline int helper_index(void) {
  return 0;
}

static inline void in_bands(RowsWork *work, void *context, uint32_t rows, uint32_t multiple,
                            uint64_t pixels) {
  (void)multiple, (void)pixels;
  work(context, 0, rows);
}

#endif

// In GC::Sweep: a page on which nothing is left goes back to the heap. AIR first frees every object of it,
// which clears them one by one, and then GCHeap::Partition::FreeInternal clears the whole page. The first
// pass took a third of the sweep's time. Only a profiler learns something from it (recordDeallocationSample).
#include "../../air-names.h"

void GCAlloc_SweepGuts(void *alloc, void *block);
void *GetSampler(void);

void reflashed_sweep_empty_page(void *alloc, void *block) {
  if (GetSampler()) {
    GCAlloc_SweepGuts(alloc, block);
  }
}

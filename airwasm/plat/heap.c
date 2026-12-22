// GCHeap grows by whole blocks of 4 KB and adds room for its own records, so close to 4 GB the size wraps and the heap
// takes a small region for the big one (new ByteArray().length = 0xffffc000 wrote past the end of memory). Flash Player
// throws Error #1000 there. 7: HeapExpandStatus for "over the heap limit", which the callers turn into that error.
#include <stdint.h>
#include <stdbool.h>
extern bool air_orig_ExpandHeap(void *partition, uint32_t blocks, int *status);
bool _ZN4MMgc6GCHeap9Partition18ExpandHeapInternalEmPNS0_16HeapExpandStatusE(void *partition, uint32_t blocks, int *status) {
  if (blocks > 0xf0000) { if (status) *status = 7; return false; }
  return air_orig_ExpandHeap(partition, blocks, status);
}

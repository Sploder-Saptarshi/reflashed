// mmgc_port.cpp: replaces AIR's MMgcPortMac and MacPortUtils (Mach VM calls) for wasm32.
// Compiled directly for wasm32; only scalar arguments, mangled names match AIR's armv7 build.
#include <stddef.h>  // (unsigned long, not size_t: AIR mangles armv7 size_t as unsigned long)
#include <stdint.h>
extern "C" {
void *valloc(size_t);
void free(void *);
double host_now(void);
}
extern "C" uintptr_t rt_stack_high(void);

// No virtual memory in wasm: GCHeap then asks for aligned blocks and never reserves. Blocks of 1 MB and more
// are the exception (GCHeap::LargeAlloc, on by native/retarget/ir-patches.txt): they are "reserved" at
// address 0, so they come straight from malloc and go back when they are freed. In the heap's own regions a
// big free block is only kept, and wasm memory never shrinks.
bool AVMPI_useVirtualMemory() {
  return false;
}

// blocks come from malloc, which recycles memory
bool AVMPI_areNewPagesDirty() {
  return true;
}

bool AVMPI_canMergeContiguousRegions() {
  return false;
}

bool AVMPI_canCommitAlreadyCommittedMemory() {
  return true;
}

unsigned long AVMPI_getPrivateResidentPageCount() {
  return 0;
}

void AVMPI_cleanStack(unsigned long) {}

extern "C" {
void *pthread_self(void);
void *pthread_get_stackaddr_np(void *);
}

uintptr_t AVMPI_getThreadStackBase() {
  return (uintptr_t)pthread_get_stackaddr_np(pthread_self());
}

void *AVMPI_reserveMemoryRegion(void *at, unsigned long n) {
  return at ? 0 : valloc(n);
}

bool AVMPI_releaseMemoryRegion(void *p, unsigned long) {
  if (p) {
    free(((void **)p)[-1]);
  }
  return true;
}

bool AVMPI_commitMemory(void *, unsigned long) {
  return true;
}

bool AVMPI_decommitMemory(char *, unsigned long) {
  return false;
}

void *AVMPI_allocateAlignedMemory(unsigned long n) {
  return valloc(n);
}

void AVMPI_releaseAlignedMemory(void *p) {
  if (p) {
    free(((void **)p)[-1]);
  }
}

unsigned long VMPI_getVMPageSize() {
  return 4096;
}

// microseconds. Never twice the same: browsers round their clock (Firefox to 1 ms or more), and MMgc's policy
// divides the bytes it marked by the time that took. 0 time makes its mark rate infinite or NaN, and it then
// does not collect again before memory runs out.
uint64_t VMPI_getPerformanceCounter() {
  static uint64_t last;
  uint64_t now = (uint64_t)(host_now() * 1000.0);
  last = now > last + 100 ? now : last + 100;
  return last;
}

uint64_t VMPI_getPerformanceFrequency() {
  return 1000000;
}

extern "C" {
int g_WhichNativeLock = 0;
}

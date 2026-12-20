// port.cpp: replaces AIR's MMgcPortMac and MacPortUtils (Mach VM calls) for wasm32.
// Compiled directly for wasm32; only scalar arguments, mangled names match AIR's armv7 build.
#include <stddef.h>
#include <stdint.h>
extern "C" { void *valloc(size_t); void free(void*); void *memset(void*, int, size_t); double host_now(void); }
extern "C" unsigned char __stack_high;

// No virtual memory in wasm: GCHeap then asks for aligned blocks and never reserves.
bool AVMPI_useVirtualMemory() { return false; }
bool AVMPI_areNewPagesDirty() { return true; }   // blocks come from malloc, which recycles memory
bool AVMPI_canMergeContiguousRegions() { return false; }
bool AVMPI_canCommitAlreadyCommittedMemory() { return true; }
size_t AVMPI_getPrivateResidentPageCount() { return 0; }
void AVMPI_cleanStack(size_t) {}
uintptr_t AVMPI_getThreadStackBase() { return (uintptr_t)&__stack_high; }
void *AVMPI_reserveMemoryRegion(void *, size_t) { return 0; }
bool AVMPI_releaseMemoryRegion(void *, size_t) { return false; }
bool AVMPI_commitMemory(void *, size_t) { return false; }
bool AVMPI_decommitMemory(char *, size_t) { return false; }
void *AVMPI_allocateAlignedMemory(size_t n) { return valloc(n); }
void AVMPI_releaseAlignedMemory(void *p) { if (p) free(((void**)p)[-1]); }

size_t VMPI_getVMPageSize() { return 4096; }
uint64_t VMPI_getPerformanceCounter() { return (uint64_t)(host_now() * 1000.0); }   // microseconds
uint64_t VMPI_getPerformanceFrequency() { return 1000000; }
extern "C" { int g_WhichNativeLock = 0; }

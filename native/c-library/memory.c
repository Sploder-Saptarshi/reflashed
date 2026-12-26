// malloc, and memcpy and its relatives.
#include "../platform/threads/helpers.h"
#include "c-library.h"

// Helper threads allocate too, the only time that there are others
#ifdef REFLASHED_THREADS
static volatile int32_t heap_lock;

static inline void lock_heap(void) {
  if (jobs_in_flight) {
    lock_word(&heap_lock);
  }
}

static inline void unlock_heap(void) {
  if (jobs_in_flight) {
    unlock_word(&heap_lock);
  }
}
#else
static inline void lock_heap(void) {}

static inline void unlock_heap(void) {}
#endif

// ---- The end of the heap: wasm memory, which only grows

enum {
  WASM_PAGE = 65536,
  HEADER_SIZE = 16,  // before each block
  LARGE_UNIT = 4096,  // large blocks are multiples of it, header included
  LARGEST_SMALL = 1 << 18,  // header included
  LARGE_CLASS = 99,  // in the header's size_class
};

#define LARGEST_REQUEST 0xffff0000u  // the sizes worked out from a larger one would wrap

extern unsigned char __heap_base;
static uintptr_t heap_end;

// NULL if wasm memory can't grow that far
static void *extend_heap(size_t size) {
  if (!heap_end) {
    heap_end = ((uintptr_t)&__heap_base + 15) & ~15u;
  }
  uintptr_t start = heap_end, end = start + size;
  if (end < start) {
    return 0;
  }
  uintptr_t memory_end = __builtin_wasm_memory_size(0) * (uintptr_t)WASM_PAGE;
  if (end > memory_end) {
    size_t pages = (end - memory_end + WASM_PAGE - 1) / WASM_PAGE;
    if (__builtin_wasm_memory_grow(0, pages) == (size_t)-1) {
      return 0;
    }
  }
  heap_end = end;
  return (void *)start;
}

// ---- The allocator
//
// A header before each block holds its size and its class. Small blocks come from free lists, one per power
// of two. Large ones (bitmaps, ByteArrays, MMgc's regions, whole SWFs) are cut from a list of free spans kept
// in address order: best fit, the rest of a span stays free, neighbours merge when freed, and a free span at
// the end of the heap grows instead of being left behind. wasm memory never shrinks, so without splitting and
// merging a freed 500 MB block could be lost to a 2 MB request.

typedef struct {
  size_t size;  // header included
  size_t size_class;  // log2 of the size, or LARGE_CLASS
} Header;

// a free large block
typedef struct Span {
  size_t size, size_class;  // as in Header
  struct Span *next;
} Span;

// a free small block, at the address that malloc had returned
typedef struct FreeBlock {
  struct FreeBlock *next;
} FreeBlock;

static FreeBlock *free_blocks[32];  // by class
static Span *free_spans;  // by address, never two adjacent

static Header *header_of(const void *block) {
  return (Header *)((unsigned char *)block - HEADER_SIZE);
}

static void *block_of(void *header) {
  return (unsigned char *)header + HEADER_SIZE;
}

static uintptr_t end_of(const Span *span) {
  return (uintptr_t)span + span->size;
}

static size_t large_size(size_t request) {
  return (request + HEADER_SIZE + LARGE_UNIT - 1) & ~(size_t)(LARGE_UNIT - 1);
}

static unsigned class_of(size_t size) {
  unsigned size_class = 4;
  while (((size_t)1 << size_class) < size) {
    size_class++;
  }
  return size_class;
}

static void release_span(Span *freed) {
  Span *before = 0, *after = free_spans;
  while (after && after < freed) {
    before = after;
    after = after->next;
  }
  if (after && end_of(freed) == (uintptr_t)after) {
    freed->size += after->size;
    after = after->next;
  }
  freed->next = after;
  if (before && end_of(before) == (uintptr_t)freed) {
    before->size += freed->size;
    before->next = after;
  } else if (before) {
    before->next = freed;
  } else {
    free_spans = freed;
  }
}

// Cuts `size` bytes off the front of the free span that `link` points to
static Span *take_from_span(Span **link, size_t size) {
  Span *span = *link;
  if (span->size > size) {
    Span *rest = (Span *)((unsigned char *)span + size);
    rest->size = span->size - size;
    rest->next = span->next;
    *link = rest;
    span->size = size;
  } else {
    *link = span->next;
  }
  span->size_class = LARGE_CLASS;
  return span;
}

static void *allocate_large(size_t size) {
  Span **best = 0, **link = &free_spans, **last = 0;
  for (; *link; link = &(*link)->next) {
    if ((*link)->size >= size && (!best || (*link)->size < (*best)->size)) {
      best = link;
    }
    last = link;
  }
  if (!best && last && end_of(*last) == heap_end) {  // the last span reaches the end of the heap: grow it
    if (!extend_heap(size - (*last)->size)) {
      return 0;
    }
    (*last)->size = size;
    best = last;
  }
  if (best) {
    return block_of(take_from_span(best, size));
  }
  Header *header = extend_heap(size);
  if (!header) {
    return 0;
  }
  *header = (Header){size, LARGE_CLASS};
  return block_of(header);
}

static void *allocate_small(unsigned size_class) {
  FreeBlock *reused = free_blocks[size_class];
  if (reused) {
    free_blocks[size_class] = reused->next;
    return reused;
  }
  Header *header = extend_heap((size_t)1 << size_class);
  if (!header) {
    return 0;
  }
  *header = (Header){(size_t)1 << size_class, size_class};
  return block_of(header);
}

void *malloc(size_t size) {
  if (size == 0) {
    size = 1;
  }
  if (size > LARGEST_REQUEST) {
    return 0;
  }
  lock_heap();
  void *block = size + HEADER_SIZE > LARGEST_SMALL ? allocate_large(large_size(size))
                                                   : allocate_small(class_of(size + HEADER_SIZE));
  unlock_heap();
  return block;
}

void free(void *block) {
  if (!block) {
    return;
  }
  Header *header = header_of(block);
  lock_heap();
  if (header->size_class == LARGE_CLASS) {
    release_span((Span *)header);
  } else {
    FreeBlock *freed = block;
    freed->next = free_blocks[header->size_class];
    free_blocks[header->size_class] = freed;
  }
  unlock_heap();
}

// A large block takes the free span (or fresh memory) right after it, so that a growing buffer needs no
// second copy
static int grow_in_place(void *block, size_t size) {
  Header *header = header_of(block);
  if (header->size_class != LARGE_CLASS || size > LARGEST_REQUEST) {
    return 0;
  }
  size_t needed = large_size(size), more = needed - header->size;
  uintptr_t end = (uintptr_t)header + header->size;
  Span **link = &free_spans;
  while (*link && (uintptr_t)*link < end) {
    link = &(*link)->next;
  }
  if (*link && (uintptr_t)*link == end) {
    if ((*link)->size < more) {
      if (end_of(*link) != heap_end || !extend_heap(more - (*link)->size)) {
        return 0;
      }
      (*link)->size = more;
    }
    take_from_span(link, more);
  } else if (end != heap_end || !extend_heap(more)) {
    return 0;
  }
  header->size = needed;
  return 1;
}

size_t malloc_size(const void *block) {
  return block ? header_of(block)->size - HEADER_SIZE : 0;
}

/* Small copies stay in wasm: V8 runs memory.copy/fill through a call into the C library, which
 * dominated the interpreter profile (92% of ticks in libc) for AVM2's many tiny copies. */
void *memcpy(void *d, const void *s, size_t n) {
  if (n <= 64) {
    unsigned char *x = d;
    const unsigned char *y = s;
    while (n >= 4) {
      *(uint32_t *)x = *(const uint32_t *)y;
      x += 4;
      y += 4;
      n -= 4;
    }
    while (n--) {
      *x++ = *y++;
    }
    return d;
  }
  {
    void *dd = d;
    const void *ss = s;
    __builtin_memcpy(dd, ss, n);
  }
  return d;
}

void *memmove(void *d, const void *s, size_t n) {
  if (n <= 64 && ((const unsigned char *)s >= (unsigned char *)d + n ||
                  (const unsigned char *)s + n <= (unsigned char *)d)) {
    return memcpy(d, s, n);
  }
  __builtin_memmove(d, s, n);
  return d;
}

void *memset(void *d, int c, size_t n) {
  if (n <= 64) {
    unsigned char *x = d;
    uint32_t w = (unsigned char)c * 0x01010101u;
    while (n >= 4) {
      *(uint32_t *)x = w;
      x += 4;
      n -= 4;
    }
    while (n--) {
      *x++ = (unsigned char)c;
    }
    return d;
  }
  {
    void *dd = d;
    __builtin_memset(dd, c, n);
  }
  return d;
}

void *calloc(size_t count, size_t size) {
  void *block = malloc(count * size);
  if (block) {
    memset(block, 0, count * size);
  }
  return block;
}

void *realloc(void *block, size_t size) {
  if (!block) {
    return malloc(size);
  }
  size_t old_size = malloc_size(block);
  if (size <= old_size) {
    return block;
  }
  lock_heap();
  _Bool is_grown = grow_in_place(block, size);
  unlock_heap();
  if (is_grown) {
    return block;
  }
  void *moved = malloc(size);
  if (moved) {
    memcpy(moved, block, old_size);
    free(block);
  }
  return moved;
}

// Page aligned, by allocating more: the pointer to give to free() is kept right before the block
void *valloc(size_t size) {
  unsigned char *raw = size > 0xfffe0000u ? 0 : malloc(size + LARGE_UNIT + HEADER_SIZE);
  if (!raw) {
    return 0;
  }
  uintptr_t aligned = ((uintptr_t)raw + HEADER_SIZE + LARGE_UNIT - 1) & ~(uintptr_t)(LARGE_UNIT - 1);
  ((void **)aligned)[-1] = raw;
  return (void *)aligned;
}

void *__memcpy_chk(void *d, const void *s, size_t n, size_t dl) {
  (void)dl;
  return memcpy(d, s, n);
}

void memset_pattern16(void *b, const void *pat, size_t len) {
  unsigned char *d = b;
  const unsigned char *p = pat;
  for (size_t i = 0; i < len; i++) {
    d[i] = p[i & 15];
  }
}

int memcmp(const void *a, const void *b, size_t n) {
  const unsigned char *x = a, *y = b;
  for (size_t i = 0; i < n; i++) {
    if (x[i] != y[i]) {
      return x[i] - y[i];
    }
  }
  return 0;
}

void *memchr(const void *s, int c, size_t n) {
  const unsigned char *p = s;
  for (size_t i = 0; i < n; i++) {
    if (p[i] == (unsigned char)c) {
      return (void *)(p + i);
    }
  }
  return 0;
}

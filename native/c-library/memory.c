// malloc, and memcpy and its relatives.
#include "c-library.h"

static uintptr_t brk_cur;
extern unsigned char __heap_base;

static void *sbrk_(size_t n) {
  if (!brk_cur) {
    brk_cur = ((uintptr_t)&__heap_base + 15) & ~15u;
  }
  uintptr_t p = brk_cur, e = p + n;
  if (e < p) {
    return 0;
  }
  uintptr_t have = __builtin_wasm_memory_size(0) * 65536u;
  if (e > have) {
    size_t pages = (e - have + 65535) / 65536;
    if (__builtin_wasm_memory_grow(0, pages) == (size_t)-1) {
      return 0;
    }
  }
  brk_cur = e;
  return (void *)p;
}

/* Allocator: a 16-byte header before each block holds its size and its class. Blocks up to 256 KB come from
 * free lists per power-of-two class. Larger ones (bitmaps, ByteArrays, MMgc's regions, whole SWFs) are cut
 * from a list of free spans kept in address order: best fit, the rest of a span stays free, neighbours merge
 * when freed and a free span at the end of memory grows instead of being left behind. wasm memory never
 * shrinks, so without splitting and merging a freed 500 MB block could be lost to a 2 MB request. */
typedef struct FreeBlk {
  struct FreeBlk *next;
} FreeBlk;

typedef struct Span {
  size_t size, cls;
  struct Span *next;
  size_t pad;
} Span; /* cls, size: the header of a block in use */

#define SMALL_MAX (1u << 18)
#define BIG 99
static FreeBlk *bins[32];
static Span *spans; /* free, by address, never two adjacent */

static unsigned cls_of(size_t n) {
  unsigned c = 4;
  while (((size_t)1 << c) < n) {
    c++;
  }
  return c;
}

static void span_free(Span *b) {
  Span *prev = 0, *n = spans;
  while (n && n < b) {
    prev = n;
    n = n->next;
  }
  if (n && (unsigned char *)b + b->size == (unsigned char *)n) {
    b->size += n->size;
    n = n->next;
  }
  b->next = n;
  if (prev && (unsigned char *)prev + prev->size == (unsigned char *)b) {
    prev->size += b->size;
    prev->next = n;
  } else if (prev) {
    prev->next = b;
  } else {
    spans = b;
  }
}

/* cut `need` bytes off the front of free span *pp */
static Span *span_take(Span **pp, size_t need) {
  Span *b = *pp;
  if (b->size > need) {
    Span *r = (Span *)((unsigned char *)b + need);
    r->size = b->size - need;
    r->next = b->next;
    *pp = r;
    b->size = need;
  } else {
    *pp = b->next;
  }
  b->cls = BIG;
  return b;
}

static void *big_alloc(size_t need) {
  Span **best = 0, **pp = &spans, **last = 0;
  for (; *pp; pp = &(*pp)->next) {
    if ((*pp)->size >= need && (!best || (*pp)->size < (*best)->size)) {
      best = pp;
    }
    last = pp;
  }
  if (!best && last &&
      (uintptr_t)*last + (*last)->size == brk_cur) { /* the last span reaches the end of memory: grow it */
    size_t more = need - (*last)->size;
    if (!sbrk_(more)) {
      return 0;
    }
    (*last)->size += more;
    best = last;
  }
  if (best) {
    return (unsigned char *)span_take(best, need) + 16;
  }
  Span *b = sbrk_(need);
  if (!b) {
    return 0;
  }
  b->size = need;
  b->cls = BIG;
  return (unsigned char *)b + 16;
}

void *malloc(size_t n) {
  if (n == 0) {
    n = 1;
  }
  if (n > 0xffff0000u) {
    return 0; /* the sizes below would wrap */
  }
  size_t need = n + 16;
  if (need > SMALL_MAX) {
    return big_alloc((need + 4095) & ~4095u);
  }
  unsigned c = cls_of(need);
  FreeBlk *b = bins[c];
  if (b) {
    bins[c] = b->next;
    return b;
  }
  unsigned char *p = sbrk_((size_t)1 << c);
  if (!p) {
    return 0;
  }
  ((size_t *)p)[0] = (size_t)1 << c;
  ((size_t *)p)[1] = c;
  return p + 16;
}

void free(void *q) {
  if (!q) {
    return;
  }
  size_t c = ((size_t *)((unsigned char *)q - 16))[1];
  if (c == BIG) {
    span_free((Span *)((unsigned char *)q - 16));
    return;
  }
  FreeBlk *b = q;
  b->next = bins[c];
  bins[c] = b;
}

/* a big block takes the free span (or fresh memory) right after it, so growing buffers need no second copy */
static int big_grow(void *q, size_t n) {
  Span *b = (Span *)((unsigned char *)q - 16);
  if (b->cls != BIG || n > 0xffff0000u) {
    return 0;
  }
  size_t need = (n + 16 + 4095) & ~4095u, more = need - b->size;
  uintptr_t end = (uintptr_t)b + b->size;
  Span **pp = &spans;
  while (*pp && (uintptr_t)*pp < end) {
    pp = &(*pp)->next;
  }
  if (*pp && (uintptr_t)*pp == end) {
    if ((*pp)->size < more) {
      if (end + (*pp)->size != brk_cur || !sbrk_(more - (*pp)->size)) {
        return 0;
      }
      (*pp)->size = more;
    }
    span_take(pp, more);
  } else if (end != brk_cur || !sbrk_(more)) {
    return 0;
  }
  b->size = need;
  return 1;
}

size_t malloc_size(const void *q) {
  return q ? ((size_t *)((unsigned char *)q - 16))[0] - 16 : 0;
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

void *calloc(size_t a, size_t b) {
  void *p = malloc(a * b);
  if (p) {
    memset(p, 0, a * b);
  }
  return p;
}

void *realloc(void *q, size_t n) {
  if (!q) {
    return malloc(n);
  }
  size_t o = malloc_size(q);
  if (n <= o || big_grow(q, n)) {
    return q;
  }
  void *p = malloc(n);
  if (p) {
    memcpy(p, q, o);
    free(q);
  }
  return p;
}

void *valloc(size_t n) { /* page aligned: over-allocate and keep the original pointer before the block */
  unsigned char *raw = n > 0xfffe0000u ? 0 : malloc(n + 4096 + 16);
  if (!raw) {
    return 0;
  }
  uintptr_t a = ((uintptr_t)raw + 16 + 4095) & ~4095u;
  ((void **)a)[-1] = raw;
  ((size_t *)a)[-2] = 0xA11A;
  return (void *)a;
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

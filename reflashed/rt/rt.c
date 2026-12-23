/* rt.c: C library, Darwin and C++ ABI stand-ins for AIR 32's engine bitcode on wasm32.
 * AIR's code was compiled for armv7 iOS; everything here is scalar or uses layouts that are the same on
 * wasm32 (checked per struct where it matters). Single-threaded: pthread calls are no-ops or fail. */
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#ifdef __wasm__
#  define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
#else
#  define IMPORT(n) /* native reference build: provided by rt_native.c */
#endif

IMPORT("host_write") void host_write(int fd, const char *p, int n);
IMPORT("host_now") double host_now(void); /* ms, monotonic */
IMPORT("host_date") double host_date(void); /* ms since epoch */
IMPORT("host_abort") void host_abort(int code) __attribute__((noreturn));
IMPORT("m_sin") double m_sin(double);
IMPORT("m_cos") double m_cos(double);
IMPORT("m_tan") double m_tan(double);
IMPORT("m_asin") double m_asin(double);
IMPORT("m_acos") double m_acos(double);
IMPORT("m_atan") double m_atan(double);
IMPORT("m_atan2") double m_atan2(double, double);
IMPORT("m_exp") double m_exp(double);
IMPORT("m_log") double m_log(double);
IMPORT("m_pow") double m_pow(double, double);
IMPORT("m_fmod") double m_fmod(double, double);

/* ---------------- memory ---------------- */
static uintptr_t brk_cur;
#ifdef __wasm__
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
#else
extern void *native_sbrk(size_t n);

static void *sbrk_(size_t n) {
  return native_sbrk(n);
}
#endif
/* Allocator: a 16-byte header before each block holds its size and its class. Blocks up to 256 KB come from
 * free lists per power-of-two class. Larger ones (bitmaps, ByteArrays, MMgc's regions, whole SWFs) are cut
 * from a list of free spans kept in address order: best fit, the rest of a span stays free, neighbours merge
 * when freed and a free span at the end of memory grows instead of being left behind. wasm memory never
 * shrinks, so a span that is not split and merged is lost: before Session 79 a freed 500 MB block could serve
 * a 2 MB request. */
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
#ifndef __wasm__ /* native: no memory.copy; plain string instructions */
#  define __builtin_memcpy(d, s, n) __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n)::"memory")
#  define __builtin_memset(d, c, n) __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory")

static void native_memmove(unsigned char *d, const unsigned char *s, size_t n) {
  if (d < s) {
    while (n--) {
      *d++ = *s++;
    }
  } else {
    d += n;
    s += n;
    while (n--) {
      *--d = *--s;
    }
  }
}

#  define __builtin_memmove(d, s, n) native_memmove(d, s, n)
#endif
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

size_t strlen(const char *s) {
  size_t n = 0;
  while (s[n]) {
    n++;
  }
  return n;
}

int strcmp(const char *a, const char *b) {
  while (*a && *a == *b) {
    a++, b++;
  }
  return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n) {
  for (; n; n--, a++, b++) {
    if (*a != *b) {
      return (unsigned char)*a - (unsigned char)*b;
    }
    if (!*a) {
      return 0;
    }
  }
  return 0;
}

char *strncpy(char *d, const char *s, size_t n) {
  size_t i = 0;
  for (; i < n && s[i]; i++) {
    d[i] = s[i];
  }
  for (; i < n; i++) {
    d[i] = 0;
  }
  return d;
}

char *strcat(char *d, const char *s) {
  char *p = d + strlen(d);
  while ((*p++ = *s++))
    ;
  return d;
}

char *strncat(char *d, const char *s, size_t n) {
  char *p = d + strlen(d);
  while (n-- && *s) {
    *p++ = *s++;
  }
  *p = 0;
  return d;
}

long strtol(const char *s, char **end, int base) {
  while (*s == ' ' || *s == '\t' || *s == '\n') {
    s++;
  }
  int neg = 0;
  if (*s == '-') {
    neg = 1, s++;
  } else if (*s == '+') {
    s++;
  }
  if ((base == 0 || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
    s += 2;
    base = 16;
  }
  if (base == 0) {
    base = (*s == '0') ? 8 : 10;
  }
  long v = 0;
  for (;; s++) {
    int d = (*s >= '0' && *s <= '9')   ? *s - '0'
            : (*s >= 'a' && *s <= 'z') ? *s - 'a' + 10
            : (*s >= 'A' && *s <= 'Z') ? *s - 'A' + 10
                                       : 99;
    if (d >= base) {
      break;
    }
    v = v * base + d;
  }
  if (end) {
    *end = (char *)s;
  }
  return neg ? -v : v;
}

int atoi(const char *s) {
  return (int)strtol(s, 0, 10);
}

char *getenv(const char *n) {
  (void)n;
  return 0;
}

static void swapb(char *a, char *b, size_t w) {
  while (w--) {
    char t = *a;
    *a++ = *b;
    *b++ = t;
  }
}

void qsort(void *base, size_t n, size_t w,
           int (*cmp)(const void *, const void *)) { /* insertion sort for small, shell sort otherwise */
  char *b = base;
  for (size_t gap = n / 2; gap > 0; gap /= 2) {
    for (size_t i = gap; i < n; i++) {
      for (size_t j = i; j >= gap && cmp(b + (j - gap) * w, b + j * w) > 0; j -= gap) {
        swapb(b + (j - gap) * w, b + j * w, w);
      }
    }
  }
}

void *bsearch(const void *key, const void *base, size_t n, size_t w, int (*cmp)(const void *, const void *)) {
  size_t lo = 0, hi = n;
  while (lo < hi) {
    size_t m = (lo + hi) / 2;
    int c = cmp(key, (const char *)base + m * w);
    if (!c) {
      return (char *)base + m * w;
    }
    if (c < 0) {
      hi = m;
    } else {
      lo = m + 1;
    }
  }
  return 0;
}

/* ---------------- math ---------------- */
double sin(double x) {
  return m_sin(x);
}

double cos(double x) {
  return m_cos(x);
}

double tan(double x) {
  return m_tan(x);
}

double asin(double x) {
  return m_asin(x);
}

double acos(double x) {
  return m_acos(x);
}

double atan(double x) {
  return m_atan(x);
}

double atan2(double y, double x) {
  return m_atan2(y, x);
}

double exp(double x) {
  return m_exp(x);
}

double log(double x) {
  return m_log(x);
}

double pow(double x, double y) {
  return m_pow(x, y);
}

double fmod(double x, double y) {
  return m_fmod(x, y);
}

double frexp(double x, int *e) {
  union {
    double d;
    uint64_t u;
  } v = {x};

  int ex = (int)((v.u >> 52) & 0x7ff);
  if (ex == 0) {
    if (x == 0) {
      *e = 0;
      return x;
    }
    x *= 0x1p54;
    v.d = x;
    ex = (int)((v.u >> 52) & 0x7ff) - 54;
  } else if (ex == 0x7ff) {
    *e = 0;
    return x;
  }
  *e = ex - 1022;
  v.u = (v.u & ~(0x7ffull << 52)) | (1022ull << 52);
  return v.d;
}

double modf(double x, double *ip) {
  double t = __builtin_trunc(x);
  *ip = t;
  return (x == t) ? __builtin_copysign(0.0, x) : x - t;
}

/* ---------------- stdio ---------------- */
typedef struct FILE_ {
  int fd;
} FILE_;

static FILE_ f_out = {1}, f_err = {2};
__attribute__((weak)) void *__stdoutp = &f_out, *__stderrp = &f_err, *__stdinp = 0;

static void emit(char **o, char *end, size_t *cnt, char c) {
  if (*o < end) {
    *(*o)++ = c;
  }
  (*cnt)++;
}

static void emits(char **o, char *end, size_t *cnt, const char *s, int prec) {
  for (int i = 0; s[i] && (prec < 0 || i < prec); i++) {
    emit(o, end, cnt, s[i]);
  }
}

static int fmt_u(char *buf, unsigned long long v, int base, int upper) {
  char t[24];
  int n = 0;
  do {
    int d = (int)(v % base);
    t[n++] = d < 10 ? '0' + d : (upper ? 'A' : 'a') + d - 10;
    v /= base;
  } while (v);
  for (int i = 0; i < n; i++) {
    buf[i] = t[n - 1 - i];
  }
  buf[n] = 0;
  return n;
}

static void fmt_f(char *buf, double v, int prec, char conv) { /* small %f/%g/%e: enough for diagnostics */
  char *p = buf;
  if (v != v) {
    buf[0] = 'n';
    buf[1] = 'a';
    buf[2] = 'n';
    buf[3] = 0;
    return;
  }
  if (v < 0) {
    *p++ = '-';
    v = -v;
  }
  if (v > 1e300 * 10) {
    p[0] = 'i';
    p[1] = 'n';
    p[2] = 'f';
    p[3] = 0;
    return;
  }
  if (prec < 0) {
    prec = 6;
  }
  if (conv == 'e' || (conv == 'g' && (v >= 1e16 || (v < 1e-4 && v != 0)))) {
    int e = 0;
    while (v >= 10) {
      v /= 10, e++;
    }
    while (v < 1 && v != 0) {
      v *= 10, e--;
    }
    unsigned long long ip = (unsigned long long)v;
    p += fmt_u(p, ip, 10, 0);
    *p++ = '.';
    double fr = v - ip;
    for (int i = 0; i < prec; i++) {
      fr *= 10;
      int d = (int)fr;
      *p++ = '0' + d;
      fr -= d;
    }
    *p++ = 'e';
    *p++ = e < 0 ? '-' : '+';
    if (e < 0) {
      e = -e;
    }
    if (e < 10) {
      *p++ = '0';
    }
    p += fmt_u(p, e, 10, 0);
    *p = 0;
    return;
  }
  double r = 0.5;
  for (int i = 0; i < prec; i++) {
    r /= 10;
  }
  v += r;
  unsigned long long ip = (unsigned long long)v;
  p += fmt_u(p, ip, 10, 0);
  double fr = v - (double)ip;
  if (prec) {
    *p++ = '.';
    for (int i = 0; i < prec; i++) {
      fr *= 10;
      int d = (int)fr;
      *p++ = '0' + d;
      fr -= d;
    }
  }
  *p = 0;
  if (conv == 'g' && prec) {
    while (p > buf && p[-1] == '0') {
      *--p = 0;
    }
    if (p > buf && p[-1] == '.') {
      *--p = 0;
    }
  }
}

/* the callers are armv7 code, which passes variadic doubles and long longs on 4-byte slots
   (tools/air/FreezeLayout.cpp); clang's va_arg for wasm32 would skip to an 8-byte boundary */
static unsigned long long va_8(va_list *ap) {
  unsigned long long v;
  char *p = *(char **)ap;
  memcpy(&v, p, 8);
  *(char **)ap = p + 8;
  return v;
}

static double va_d(va_list *ap) {
  union {
    unsigned long long u;
    double d;
  } v = {va_8(ap)};

  return v.d;
}

int vsnprintf(char *out, size_t n, const char *f, va_list ap) {
  char *o = out, *end = n ? out + n - 1 : out;
  size_t cnt = 0;
  for (; *f; f++) {
    if (*f != '%') {
      emit(&o, end, &cnt, *f);
      continue;
    }
    f++;
    int left = 0, zero = 0, width = 0, prec = -1, lng = 0, plus = 0, sp = 0, alt = 0;
    for (;; f++) {
      if (*f == '-') {
        left = 1;
      } else if (*f == '0') {
        zero = 1;
      } else if (*f == '+') {
        plus = 1;
      } else if (*f == ' ') {
        sp = 1;
      } else if (*f == '#') {
        alt = 1;
      } else {
        break;
      }
    }
    if (*f == '*') {
      width = va_arg(ap, int);
      f++;
    } else {
      while (*f >= '0' && *f <= '9') {
        width = width * 10 + *f++ - '0';
      }
    }
    if (*f == '.') {
      f++;
      prec = 0;
      if (*f == '*') {
        prec = va_arg(ap, int);
        f++;
      } else {
        while (*f >= '0' && *f <= '9') {
          prec = prec * 10 + *f++ - '0';
        }
      }
    }
    while (*f == 'l' || *f == 'h' || *f == 'z' || *f == 'j' || *f == 't' || *f == 'q') {
      if (*f == 'l' || *f == 'q') {
        lng++;
      }
      f++;
    }
    char buf[352];
    const char *s = buf;
    char conv = *f;
    int neg = 0;
    switch (conv) {
    case 'd':
    case 'i': {
      long long v = lng >= 2 ? (long long)va_8(&ap) : va_arg(ap, int);
      if (v < 0) {
        neg = 1;
        v = -v;
      }
      fmt_u(buf, (unsigned long long)v, 10, 0);
      break;
    }
    case 'u':
    case 'x':
    case 'X':
    case 'o': {
      unsigned long long v = lng >= 2 ? va_8(&ap) : va_arg(ap, unsigned int);
      fmt_u(buf, v, conv == 'o' ? 8 : conv == 'u' ? 10 : 16, conv == 'X');
      break;
    }
    case 'p': {
      buf[0] = '0';
      buf[1] = 'x';
      fmt_u(buf + 2, (uintptr_t)va_arg(ap, void *), 16, 0);
      break;
    }
    case 'c':
      buf[0] = (char)va_arg(ap, int);
      buf[1] = 0;
      break;
    case 's':
      s = va_arg(ap, const char *);
      if (!s) {
        s = "(null)";
      }
      break;
    case 'f':
    case 'F':
    case 'g':
    case 'G':
    case 'e':
    case 'E':
      fmt_f(buf, va_d(&ap), prec, conv | 32);
      prec = -1;
      break;
    case '%':
      buf[0] = '%';
      buf[1] = 0;
      break;
    default:
      buf[0] = '%';
      buf[1] = conv;
      buf[2] = 0;
      if (!conv) {
        f--;
      }
      break;
    }
    int len = (int)strlen(s);
    if (conv == 's' && prec >= 0 && prec < len) {
      len = prec;
    }
    int signc = neg || ((plus || sp) && (conv == 'd' || conv == 'i'));
    int pad = width - len - signc;
    (void)alt;
    if (!left && !zero) {
      while (pad-- > 0) {
        emit(&o, end, &cnt, ' ');
      }
    }
    if (signc) {
      emit(&o, end, &cnt, neg ? '-' : plus ? '+' : ' ');
    }
    if (!left && zero) {
      while (pad-- > 0) {
        emit(&o, end, &cnt, '0');
      }
    }
    emits(&o, end, &cnt, s, len);
    if (left) {
      while (pad-- > 0) {
        emit(&o, end, &cnt, ' ');
      }
    }
  }
  if (n) {
    *o = 0;
  }
  return (int)cnt;
}

int snprintf(char *o, size_t n, const char *f, ...) {
  va_list ap;
  va_start(ap, f);
  int r = vsnprintf(o, n, f, ap);
  va_end(ap);
  return r;
}

int sprintf(char *o, const char *f, ...) {
  va_list ap;
  va_start(ap, f);
  int r = vsnprintf(o, 1 << 20, f, ap);
  va_end(ap);
  return r;
}

int printf(const char *f, ...) {
  char b[2048];
  va_list ap;
  va_start(ap, f);
  int r = vsnprintf(b, sizeof b, f, ap);
  va_end(ap);
  host_write(1, b, (int)strlen(b));
  return r;
}

__attribute__((weak)) int fputs(const char *s, void *fp) {
  host_write(fp == &f_err ? 2 : 1, s, (int)strlen(s));
  return 0;
}

__attribute__((weak)) int _fputs(const char *s, void *fp) __attribute__((alias("fputs")));

static int fdof(void *fp) {
  return fp == &f_err ? 2 : 1;
}

__attribute__((weak)) int vfprintf(void *fp, const char *f, va_list ap) {
  char b[2048];
  int r = vsnprintf(b, sizeof b, f, ap);
  host_write(fdof(fp), b, (int)strlen(b));
  return r;
}

__attribute__((weak)) int fprintf(void *fp, const char *f, ...) {
  va_list ap;
  va_start(ap, f);
  int r = vfprintf(fp, f, ap);
  va_end(ap);
  return r;
}

__attribute__((weak)) size_t fwrite(const void *p, size_t sz, size_t n, void *fp) {
  host_write(fdof(fp), p, (int)(sz * n));
  return n;
}

__attribute__((weak)) int fputc(int c, void *fp) {
  char ch = (char)c;
  host_write(fdof(fp), &ch, 1);
  return c;
}

char *strcpy(char *d, const char *s) {
  char *r = d;
  while ((*d++ = *s++))
    ;
  return r;
}

int isalnum(int c) {
  return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z');
}

__attribute__((weak)) int fflush(void *fp) {
  (void)fp;
  return 0;
}

__attribute__((weak)) void *fopen(const char *n, const char *m) {
  (void)n;
  (void)m;
  return 0;
}

__attribute__((weak)) void *_fopen(const char *n, const char *m) __attribute__((alias("fopen")));

__attribute__((weak)) int fclose(void *fp) {
  (void)fp;
  return 0;
}

__attribute__((weak)) size_t fread(void *p, size_t a, size_t b, void *fp) {
  (void)p;
  (void)a;
  (void)b;
  (void)fp;
  return 0;
}

int sscanf(const char *s, const char *f, ...) { /* only "%d"-style integer scans are used by AIR here */
  va_list ap;
  va_start(ap, f);
  int n = 0;
  for (; *f; f++) {
    if (*f == '%') {
      f++;
      while (*f == 'l' || *f == 'h') {
        f++;
      }
      if (*f == 'd' || *f == 'u' || *f == 'i') {
        char *e;
        long v = strtol(s, &e, 10);
        if (e == s) {
          break;
        }
        *va_arg(ap, int *) = (int)v;
        s = e;
        n++;
      } else if (*f == 'x') {
        char *e;
        long v = strtol(s, &e, 16);
        if (e == s) {
          break;
        }
        *va_arg(ap, int *) = (int)v;
        s = e;
        n++;
      } else {
        break;
      }
    } else if (*s == *f) {
      s++;
    } else {
      break;
    }
  }
  va_end(ap);
  return n;
}

/* ---------------- process, time ---------------- */
void abort(void) {
  host_abort(1);
}

void exit(int c) {
  host_abort(100 + c);
}

typedef long time_t_;

struct tm_ {
  int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
  long tm_gmtoff;
  char *tm_zone;
};

struct timeval_ {
  long tv_sec;
  int tv_usec;
};

int gettimeofday(struct timeval_ *tv, void *tz) {
  (void)tz;
  double ms = host_date();
  tv->tv_sec = (long)(ms / 1000);
  tv->tv_usec = (int)((ms - tv->tv_sec * 1000.0) * 1000);
  return 0;
}

long time(long *t) {
  long s = (long)(host_date() / 1000);
  if (t) {
    *t = s;
  }
  return s;
}

static int days_from_civil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  int era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int)doe - 719468;
}

struct tm_ *gmtime_r(const long *t, struct tm_ *r) {
  long s = *t;
  long days = s / 86400, rem = s % 86400;
  if (rem < 0) {
    rem += 86400;
    days--;
  }
  r->tm_hour = (int)(rem / 3600);
  r->tm_min = (int)(rem % 3600 / 60);
  r->tm_sec = (int)(rem % 60);
  r->tm_wday = (int)((days + 4) % 7);
  if (r->tm_wday < 0) {
    r->tm_wday += 7;
  }
  long z = days + 719468;
  long era = (z >= 0 ? z : z - 146096) / 146097;
  unsigned doe = (unsigned)(z - era * 146097);
  unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  long y = (long)yoe + era * 400;
  unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  unsigned mp = (5 * doy + 2) / 153;
  unsigned d = doy - (153 * mp + 2) / 5 + 1;
  unsigned m = mp < 10 ? mp + 3 : mp - 9;
  y += m <= 2;
  r->tm_year = (int)(y - 1900);
  r->tm_mon = (int)m - 1;
  r->tm_mday = (int)d;
  r->tm_yday = (int)(days - days_from_civil((int)y, 1, 1));
  r->tm_isdst = 0;
  r->tm_gmtoff = 0;
  r->tm_zone = "UTC";
  return r;
}

struct tm_ *localtime_r(const long *t, struct tm_ *r) {
  return gmtime_r(t, r);
} /* UTC for now */

long mktime(struct tm_ *r) {
  return (long)days_from_civil(r->tm_year + 1900, (unsigned)r->tm_mon + 1, (unsigned)r->tm_mday) * 86400 +
         r->tm_hour * 3600 + r->tm_min * 60 + r->tm_sec;
}

long _mktime(struct tm_ *r) __attribute__((alias("mktime")));
#ifndef AIR_PLAYER
int nanosleep(const void *a, void *b) {
  (void)a;
  (void)b;
  return 0;
}

int _nanosleep(const void *a, void *b) __attribute__((alias("nanosleep")));

int usleep(unsigned u) {
  (void)u;
  return 0;
}

int _usleep(unsigned u) __attribute__((alias("usleep")));

int sched_yield(void) {
  return 0;
}
#endif
long sysconf(int n) {
  return n == 29 ? 4096 : n == 58 ? 1 : -1;
}

int sysctl(int *name, unsigned nl, void *old, size_t *ol, void *nw, size_t nwl) {
  (void)name;
  (void)nl;
  (void)nw;
  (void)nwl;
  if (old && ol && *ol >= 4) {
    *(int *)old = 1;
    *ol = 4;
    return 0;
  }
  return -1;
}

typedef struct {
  uint32_t numer, denom;
} mach_tb;

uint64_t mach_absolute_time(void) {
  return (uint64_t)(host_now() * 1e6);
} /* ns */

int mach_timebase_info(mach_tb *i) {
  i->numer = 1;
  i->denom = 1;
  return 0;
}

unsigned mach_task_self_ = 1;

void *mmap(void *a, size_t n, int prot, int fl, int fd, long off) {
  (void)a;
  (void)prot;
  (void)fl;
  (void)fd;
  (void)off;
  void *p = n ? valloc(n) : 0; /* no 0-byte mapping: GCHeap's size wraps to that near 4 GB */
  if (!p) {
    return (void *)-1;
  }
  memset(p, 0, n);
  return p;
}

void *_mmap(void *a, size_t n, int prot, int fl, int fd, long off) __attribute__((alias("mmap")));

int munmap(void *p, size_t n) {
  (void)n;
  if (p) {
    free(((void **)p)[-1]);
  }
  return 0;
}

int _munmap(void *p, size_t n) __attribute__((alias("munmap")));

int vm_deallocate(unsigned t, uintptr_t a, size_t n) {
  (void)t;
  return munmap((void *)a, n);
}

int vm_map(void) {
  return 1;
}

int vm_region_64(int a, void *b, void *c, int d, void *e, void *f, void *g) {
  return 1;
}

/* ---------------- Darwin ctype ---------------- */
#define CT_A 0x100
#define CT_C 0x200
#define CT_D 0x400
#define CT_G 0x800
#define CT_L 0x1000
#define CT_P 0x2000
#define CT_S 0x4000
#define CT_U 0x8000
#define CT_X 0x10000
#define CT_B 0x20000
#define CT_R 0x40000

/* struct _RuneLocale: magic[8], encoding[32], 2 fn ptrs, invalid_rune, then __runetype[256] at byte 52,
 * __maplower[256] at 1076, __mapupper[256] at 2100 (offsets from AIR's IR type). */
struct RuneLoc {
  char magic[8], enc[32];
  void *f1, *f2;
  int inval;
  uint32_t runetype[256];
  int32_t maplower[256], mapupper[256];
  char rest[64];
};
struct RuneLoc _DefaultRuneLocale;

__attribute__((constructor)) static void init_ctype(void) {
  for (int c = 0; c < 256; c++) {
    uint32_t t = 0;
    if (c < 32 || c == 127) {
      t |= CT_C;
    }
    if (c == ' ' || (c >= 9 && c <= 13)) {
      t |= CT_S;
    }
    if (c == ' ' || c == '\t') {
      t |= CT_B;
    }
    if (c >= '0' && c <= '9') {
      t |= CT_D | CT_X | CT_G | CT_R;
    }
    if (c >= 'a' && c <= 'z') {
      t |= CT_L | CT_A | CT_G | CT_R;
    }
    if (c >= 'A' && c <= 'Z') {
      t |= CT_U | CT_A | CT_G | CT_R;
    }
    if ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) {
      t |= CT_X;
    }
    if (c > 32 && c < 127 && !(t & (CT_A | CT_D))) {
      t |= CT_P | CT_G | CT_R;
    }
    if (c == ' ') {
      t |= CT_R;
    }
    if ((c >= '0' && c <= '9')) {
      t |= c - '0';
    }
    _DefaultRuneLocale.runetype[c] = t;
    _DefaultRuneLocale.maplower[c] = (c >= 'A' && c <= 'Z') ? c + 32 : c;
    _DefaultRuneLocale.mapupper[c] = (c >= 'a' && c <= 'z') ? c - 32 : c;
  }
}

unsigned long __maskrune(int c, unsigned long m) {
  return (c >= 0 && c < 256) ? (_DefaultRuneLocale.runetype[c] & m) : 0;
}

int __tolower(int c) {
  return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

int __toupper(int c) {
  return (c >= 'a' && c <= 'z') ? c - 32 : c;
}

/* ---------------- atomics (single thread) ---------------- */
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

/* ---------------- pthreads: plat/green.c (the player), threads that never start elsewhere ----------------
 */
int pipe(int *fd) {
  (void)fd;
  return -1;
}
#ifndef AIR_PLAYER
/* ---------------- pthreads (single thread) ---------------- */
static unsigned char main_thread[4096];
static void *tls_vals[256];
static unsigned tls_next = 1;

void *pthread_self(void) {
  return main_thread;
}

int pthread_key_create(unsigned long *k, void (*d)(void *)) {
  (void)d;
  if (tls_next >= 256) {
    return 12;
  }
  *k = tls_next++;
  return 0;
}

int pthread_key_delete(unsigned long k) {
  tls_vals[k & 255] = 0;
  return 0;
}

void *pthread_getspecific(unsigned long k) {
  return tls_vals[k & 255];
}

int pthread_setspecific(unsigned long k, const void *v) {
  tls_vals[k & 255] = (void *)v;
  return 0;
}

int pthread_mutex_init(void *m, const void *a) {
  (void)m;
  (void)a;
  return 0;
}

int pthread_mutex_destroy(void *m) {
  (void)m;
  return 0;
}

int pthread_mutex_lock(void *m) {
  (void)m;
  return 0;
}

int pthread_mutex_trylock(void *m) {
  (void)m;
  return 0;
}

int pthread_mutex_unlock(void *m) {
  (void)m;
  return 0;
}

int pthread_mutexattr_init(void *a) {
  (void)a;
  return 0;
}

int pthread_mutexattr_settype(void *a, int t) {
  (void)a;
  (void)t;
  return 0;
}

int pthread_cond_init(void *c, const void *a) {
  (void)c;
  (void)a;
  return 0;
}

int _pthread_cond_init(void *c, const void *a) __attribute__((alias("pthread_cond_init")));

int pthread_cond_destroy(void *c) {
  (void)c;
  return 0;
}

int pthread_cond_signal(void *c) {
  (void)c;
  return 0;
}

int pthread_cond_broadcast(void *c) {
  (void)c;
  return 0;
}

int pthread_cond_wait(void *c, void *m) {
  (void)c;
  (void)m;
  host_abort(3);
}

int _pthread_cond_wait(void *c, void *m) __attribute__((alias("pthread_cond_wait")));

int pthread_cond_timedwait_relative_np(void *c, void *m, const void *t) {
  (void)c;
  (void)m;
  (void)t;
  return 60;
}

IMPORT("host_thread_create") int host_thread_create(void *(*f)(void *), void *arg);
int air_thread_ok; /* plat/threads.c runs this one as a coroutine */

int pthread_create(void *t, const void *a, void *(*f)(void *), void *arg) {
  (void)t;
  (void)a;
  if (air_thread_ok) {
    return 0;
  }
  return host_thread_create(f, arg);
}

int pthread_join(void *t, void **r) {
  (void)t;
  (void)r;
  return 3;
}

int _pthread_join(void *t, void **r) __attribute__((alias("pthread_join")));

int pthread_detach(void *t) {
  (void)t;
  return 0;
}

void pthread_exit(void *r) {
  (void)r;
  host_abort(4);
}

int pthread_attr_init(void *a) {
  (void)a;
  return 0;
}

int pthread_attr_destroy(void *a) {
  (void)a;
  return 0;
}

int pthread_attr_getstacksize(const void *a, size_t *s) {
  (void)a;
  *s = 1 << 20;
  return 0;
}

int pthread_attr_setstacksize(void *a, size_t s) {
  (void)a;
  (void)s;
  return 0;
}

int pthread_attr_getguardsize(const void *a, size_t *s) {
  (void)a;
  *s = 4096;
  return 0;
}

int pthread_attr_setguardsize(void *a, size_t s) {
  (void)a;
  (void)s;
  return 0;
}
#endif
#ifdef __wasm__
extern unsigned char __stack_high, __stack_low; /* wasm-ld symbols */

uintptr_t rt_stack_high(void) {
  return (uintptr_t)&__stack_high;
}

uintptr_t rt_stack_low(void) {
  return (uintptr_t)&__stack_low;
}
#else
uintptr_t rt_stack_high(void);
uintptr_t rt_stack_low(void); /* rt_native.c */
#endif
#ifndef AIR_PLAYER
void *pthread_get_stackaddr_np(void *t) {
  (void)t;
  return (void *)rt_stack_high();
}
#endif

/* ---------------- C++ ABI ---------------- */
void *__dso_handle = 0;

int __cxa_atexit(void (*f)(void *), void *a, void *d) {
  (void)f;
  (void)a;
  (void)d;
  return 0;
}

void __cxa_pure_virtual(void) {
  host_abort(5);
}

void *__cxa_begin_catch(void *e) {
  return e;
}

void _ZSt9terminatev(void) {
  host_abort(6);
} /* std::terminate() */

const char _ZSt7nothrow = 0; /* std::nothrow */

void *_Znwm(size_t n) {
  return malloc(n);
} /* operator new(unsigned long) */

void *_Znam(size_t n) {
  return malloc(n);
}

void *_ZnwmRKSt9nothrow_t(size_t n, const void *t) {
  (void)t;
  return malloc(n);
}

void *_ZnamRKSt9nothrow_t(size_t n, const void *t) {
  (void)t;
  return malloc(n);
}

void _ZdlPv(void *p) {
  free(p);
}

void _ZdaPv(void *p) {
  free(p);
}

int __cxa_guard_acquire(int64_t *g) {
  return !*(char *)g;
}

void __cxa_guard_release(int64_t *g) {
  *(char *)g = 1;
}

/* ---------------- setjmp/longjmp (LLVM 18 wasm EH SjLj) ---------------- */
typedef struct {
  uint32_t id, label;
} SjEntry;

static uint32_t setjmp_id, temp_ret0;

uint32_t getTempRet0(void) {
  return temp_ret0;
}

void setTempRet0(uint32_t v) {
  temp_ret0 = v;
}

SjEntry *saveSetjmp(uint32_t *env, uint32_t label, SjEntry *table, uint32_t size) {
  setjmp_id++;
  *env = setjmp_id;
  for (uint32_t i = 0; i < size; i++) {
    if (table[i].id == 0) {
      table[i].id = setjmp_id;
      table[i].label = label;
      table[i + 1].id = 0;
      temp_ret0 = size;
      return table;
    }
  }
  size *= 2;
  table = realloc(table, sizeof(SjEntry) * (size + 1));
  setjmp_id--;
  table = saveSetjmp(env, label, table, size);
  temp_ret0 = size;
  return table;
}

uint32_t testSetjmp(uint32_t id, SjEntry *table, uint32_t size) {
  for (uint32_t i = 0; i < size && table[i].id; i++) {
    if (table[i].id == id) {
      return table[i].label;
    }
  }
  return 0;
}
#ifdef __wasm__
struct WasmLongjmpArgs {
  void *env;
  int val;
};
static struct WasmLongjmpArgs lj_args;

void __wasm_longjmp(void *env, int val) {
  lj_args.env = env;
  lj_args.val = val ? val : 1;
  __builtin_wasm_throw(1, &lj_args);
}

void longjmp(void *env, int val) {
  __wasm_longjmp(env, val);
}
#endif

#ifndef AIR_PLAYER /* the engine-only harness leaves these player modules out; the player links the real \
                      ones */
/* ---------------- symbols from player modules we leave out ---------------- */
__attribute__((weak)) char _ZTVN7avmplus11SampleClassE[256], _ZTVN7avmplus12SampleObjectE[256];

__attribute__((weak)) int _ZN7avmplus11SampleClass7gcTraceEPN4MMgc2GCEm(void *t, void *g, unsigned long c) {
  (void)t;
  (void)g;
  (void)c;
  return 0;
}

__attribute__((weak)) int _ZN7avmplus12SampleObject7gcTraceEPN4MMgc2GCEm(void *t, void *g, unsigned long c) {
  (void)t;
  (void)g;
  (void)c;
  return 0;
}

__attribute__((weak)) int
_ZN7avmplus10MutexClass17getMutexSupportedEN4MMgc5GCAPI5GCRefINS_8ToplevelEEE(void *t) {
  (void)t;
  return 0;
}

__attribute__((weak)) void *_ZN7avmplus7Isolate10newIsolateEiiPNS_9AggregateE(int a, int b, void *c) {
  (void)a;
  (void)b;
  (void)c;
  return 0;
}
#endif

#ifdef __wasm__
/* Defining _initialize makes wasm-ld build a reactor: static constructors run once, from the host, and are
 * not re-run around every exported call (the default "command" wrappers did that). */
extern void __wasm_call_ctors(void);

__attribute__((export_name("_initialize"))) void _initialize(void) {
  __wasm_call_ctors();
}
#endif

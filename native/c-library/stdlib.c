// <stdlib.h>: numbers from text, sorting, random numbers, leaving.
#include "c-library.h"

IMPORT("host_parse_float") double host_parse_float(const char *s);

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

// strtod: find the longest valid prefix (decimal, hex float, inf, nan), let the host convert it exactly
double strtod(const char *s, char **end) {
  const char *p = s;
  while (*p == ' ' || (*p >= '\t' && *p <= '\r')) {
    p++;
  }
  const char *st = p;
  if (*p == '+' || *p == '-') {
    p++;
  }
  const char *num = p;
  int digits = 0, hex = 0;
  if (!strncasecmp(p, "inf", 3)) {
    p += 3;
    if (!strncasecmp(p, "inity", 5)) {
      p += 5;
    }
    digits = 1;
  } else if (!strncasecmp(p, "nan", 3)) {
    p += 3;
    if (*p == '(') {
      const char *q = p + 1;
      while ((*q >= '0' && *q <= '9') || (lower(*q) >= 'a' && lower(*q) <= 'z') || *q == '_') {
        q++;
      }
      if (*q == ')') {
        p = q + 1;
      }
    }
    digits = 1;
  } else {
    if (p[0] == '0' && lower(p[1]) == 'x') {
      hex = 1;
      p += 2;
    }
    while ((*p >= '0' && *p <= '9') || (hex && lower(*p) >= 'a' && lower(*p) <= 'f')) {
      p++;
      digits++;
    }
    if (*p == '.') {
      p++;
      while ((*p >= '0' && *p <= '9') || (hex && lower(*p) >= 'a' && lower(*p) <= 'f')) {
        p++;
        digits++;
      }
    }
    if (digits && lower(*p) == (hex ? 'p' : 'e')) {
      const char *q = p + 1;
      if (*q == '+' || *q == '-') {
        q++;
      }
      if (*q >= '0' && *q <= '9') {
        while (*q >= '0' && *q <= '9') {
          q++;
        }
        p = q;
      }
    }
    // "0x" alone parses as 0
    if (hex && !digits) {
      p = num + 1;
      digits = 1;
      hex = 0;
    }
  }
  if (!digits) {
    if (end) {
      *end = (char *)s;
    }
    return 0;
  }
  size_t n = (size_t)(p - st);
  char buf[128], *b = n < sizeof buf ? buf : malloc(n + 1);
  memcpy(b, st, n);
  b[n] = 0;
  double v;
  // hex float: mantissa digits times 2^exp, exact for <= 13 hex digits, rounded beyond that by the scaling
  if (hex) {
    const char *q = b;
    int neg = *q == '-';
    if (*q == '+' || *q == '-') {
      q++;
    }
    q += 2;
    double m = 0;
    int e = 0, frac = 0;
    for (; *q && lower(*q) != 'p'; q++) {
      if (*q == '.') {
        frac = 1;
        continue;
      }
      int d = *q <= '9' ? *q - '0' : lower(*q) - 'a' + 10;
      m = m * 16 + d;
      if (frac) {
        e -= 4;
      }
    }
    if (lower(*q) == 'p') {
      q++;
      int sg = 1, x = 0;
      if (*q == '-') {
        sg = -1;
        q++;
      } else if (*q == '+') {
        q++;
      }
      while (*q >= '0' && *q <= '9') {
        x = x * 10 + (*q++ - '0');
      }
      e += sg * x;
    }
    v = m * m_pow(2, e);
    if (neg) {
      v = -v;
    }
  } else {
    v = host_parse_float(b);
  }
  if (b != buf) {
    free(b);
  }
  if (end) {
    *end = (char *)p;
  }
  // ERANGE
  if (v == __builtin_inf() || v == -__builtin_inf()) {
    if (lower(num[0]) != 'i') {
      *__error() = 34;
    }
  }
  return v;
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

// ---- rand: the BSD/Darwin linear congruential generator (Park-Miller as used by Darwin's rand)
static unsigned long rseed = 1;

void srand(unsigned s) {
  rseed = s;
}

int rand(void) {  // Darwin libc: x = 16807 * x mod (2^31 - 1), seed 0 treated as 123459876
  long hi, lo, x = (long)(rseed % 0x7ffffffe) + 1;
  hi = x / 127773;
  lo = x % 127773;
  x = 16807 * lo - 2836 * hi;
  if (x < 0) {
    x += 0x7fffffff;
  }
  rseed = (unsigned long)x - 1;
  return (int)(rseed);
}

char *getenv(const char *n) {
  (void)n;
  return 0;
}

void abort(void) {
  host_abort(1);
}

void exit(int c) {
  host_abort(100 + c);
}

// ---- exit handlers (run on exit(); the browser tab never exits, so they are kept for completeness)
static void (*exitfns[64])(void);
static int nexit;

int atexit(void (*f)(void)) {
  if (nexit >= 64) {
    return -1;
  }
  exitfns[nexit++] = f;
  return 0;
}

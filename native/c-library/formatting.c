// printf and scanf. <stdio.h>'s files are platform/system/stdio.c's.
#include "c-library.h"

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
   (native/retarget/passes/FreezeLayout.cpp); clang's va_arg for wasm32 would skip to an 8-byte boundary */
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

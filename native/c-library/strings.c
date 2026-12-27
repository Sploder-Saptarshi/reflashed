// <string.h> and the Darwin character tables of <ctype.h>.
#include "c_library.h"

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

char *strcpy(char *d, const char *s) {
  char *r = d;
  while ((*d++ = *s++))
    ;
  return r;
}

int isalnum(int c) {
  return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z');
}

void bzero(void *p, size_t n) {
  memset(p, 0, n);
}

char *strchr(const char *s, int c) {
  for (;; s++) {
    if (*s == (char)c) {
      return (char *)s;
    }
    if (!*s) {
      return 0;
    }
  }
}

char *strrchr(const char *s, int c) {
  const char *r = 0;
  for (;; s++) {
    if (*s == (char)c) {
      r = s;
    }
    if (!*s) {
      return (char *)r;
    }
  }
}

size_t strspn(const char *s, const char *a) {
  size_t n = 0;
  while (s[n] && strchr(a, s[n])) {
    n++;
  }
  return n;
}

size_t strcspn(const char *s, const char *r) {
  size_t n = 0;
  while (s[n] && !strchr(r, s[n])) {
    n++;
  }
  return n;
}

char *strstr(const char *h, const char *n) {
  size_t k = strlen(n);
  if (!k) {
    return (char *)h;
  }
  for (; *h; h++) {
    if (*h == *n && !strncmp(h, n, k)) {
      return (char *)h;
    }
  }
  return 0;
}

char *strdup(const char *s) {
  size_t n = strlen(s) + 1;
  char *d = malloc(n);
  if (d) {
    memcpy(d, s, n);
  }
  return d;
}

int strncasecmp(const char *a, const char *b, size_t n) {
  for (; n; n--, a++, b++) {
    int x = lower((unsigned char)*a), y = lower((unsigned char)*b);
    if (x != y || !x) {
      return x - y;
    }
  }
  return 0;
}

// ---- character classes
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

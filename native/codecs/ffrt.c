// What FFmpeg's decoders ask of a C library beyond the player's own (runtime/rt.c, platform/system/libc.c); compiled
// by ffmpeg.sh against wasi-libc's headers. Most of it is reached only from options and logging that the
// player never uses.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
__attribute__((import_module("env"), import_name("host_now"))) double host_now(void);
#undef errno
_Thread_local int errno;
#undef stderr
extern FILE *const stderr;
FILE *const stderr = 0;

struct __clockid {
  int id;
};
const struct __clockid _CLOCK_MONOTONIC, _CLOCK_REALTIME;

int clock_gettime(clockid_t c, struct timespec *t) {
  double n = host_now();
  t->tv_sec = (time_t)(n / 1000);
  t->tv_nsec = (long)((n - (double)t->tv_sec * 1000) * 1e6);
  return 0;
}

clock_t clock(void) {
  return (clock_t)(host_now() * 1000);
}

// blocks are 16-aligned
int posix_memalign(void **p, size_t a, size_t n) {
  return (*p = malloc(n)) ? 0 : ENOMEM;
}

int fcntl(int fd, int c, ...) {
  return -1;
}

int isatty(int fd) {
  return 0;
}

int strerror_r(int e, char *b, size_t n) {
  if (n) {
    b[0] = 0;
  }
  return 0;
}

size_t strftime(char *restrict b, size_t n, const char *restrict f, const struct tm *restrict t) {
  if (n) {
    b[0] = 0;
  }
  return 0;
}

unsigned long long strtoull(const char *restrict s, char **restrict e, int b) {
  return (unsigned long)strtol(s, e, b);
}

unsigned long strtoul(const char *restrict s, char **restrict e, int b) {
  return (unsigned long)strtol(s, e, b);
}

long long strtoll(const char *restrict s, char **restrict e, int b) {
  return strtol(s, e, b);
}

void ff_aom_uninit_film_grain_params(void *p) {}  // AV1's, named by the H.264 SEI code

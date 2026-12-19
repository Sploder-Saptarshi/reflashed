#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <stdint.h>
#include <string.h>
static int seq;
int mprotect(void *a, size_t n, int prot) {
  static int (*real)(void*,size_t,int);
  if (!real) real = dlsym(RTLD_NEXT, "mprotect");
  if ((prot & PROT_EXEC) && n <= (1u<<22) && n >= 4096) {
    /* dump only if range is currently readable anon (cheap check: msync-free; just try) */
    char p[256]; snprintf(p, sizeof p, "%s/%s_%03d_%08lx_%lx.bin", getenv("JD_OUT")?:".", getenv("TAG")?:"n", seq++, (unsigned long)a, (unsigned long)n);
    FILE *f = fopen(p, "wb"); if (f) { fwrite(a, 1, n, f); fclose(f); }
  }
  return real(a, n, prot);
}

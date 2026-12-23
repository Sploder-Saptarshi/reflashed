// What Darwin answers about the process and the system: an iPad of one processor with one process.
#include "c-library.h"

typedef struct {
  char sysname[256], nodename[256], release[256], version[256], machine[256];
} utsname_;

static void cpy(char *d, const char *s, size_t n) {
  size_t k = strlen(s);
  if (k >= n) {
    k = n - 1;
  }
  memcpy(d, s, k);
  d[k] = 0;
}

int uname(utsname_ *u) {
  memset(u, 0, sizeof *u);
  cpy(u->sysname, "Darwin", 256);
  cpy(u->nodename, "localhost", 256);
  cpy(u->release, "18.0.0", 256);
  cpy(u->version, "Darwin Kernel Version 18.0.0", 256);
  cpy(u->machine, "iPad7,3", 256);
  return 0;
}

unsigned getuid(void) {
  return 501;
}

// struct rusage (armv7 Darwin): two timevals {long, int}, then 14 longs
int getrusage(int who, int32_t *r) {
  (void)who;
  memset(r, 0, 72);
  double ms = host_now();
  r[0] = (int32_t)(ms / 1000);
  r[1] = (int32_t)((ms - r[0] * 1000.0) * 1000);
  return 0;
}

static int out_str(void *o, size_t *len, const char *s) {
  size_t n = strlen(s) + 1;
  if (!o) {
    *len = n;
    return 0;
  }
  if (*len < n) {
    *__error() = 12;
    return -1;
  }
  memcpy(o, s, n);
  *len = n;
  return 0;
}

static int out_int(void *o, size_t *len, int64_t v) {
  if (!o) {
    *len = *len >= 8 ? 8 : 4;
    return 0;
  }
  if (*len >= 8) {
    memcpy(o, &v, 8);
    *len = 8;
  } else if (*len >= 4) {
    int32_t w = (int32_t)v;
    memcpy(o, &w, 4);
    *len = 4;
  } else {
    *__error() = 12;
    return -1;
  }
  return 0;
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

int sysctlbyname(const char *name, void *o, size_t *len, void *nw, size_t nlen) {
  (void)nw;
  (void)nlen;
  if (!strcmp(name, "hw.machine")) {
    return out_str(o, len, "iPad7,3");
  }
  if (!strcmp(name, "hw.model")) {
    return out_str(o, len, "J207AP");
  }
  if (!strcmp(name, "kern.osversion")) {
    return out_str(o, len, "16A366");
  }
  if (!strcmp(name, "kern.osrelease")) {
    return out_str(o, len, "18.0.0");
  }
  if (!strcmp(name, "kern.ostype")) {
    return out_str(o, len, "Darwin");
  }
  if (!strcmp(name, "kern.hostname")) {
    return out_str(o, len, "localhost");
  }
  if (!strcmp(name, "hw.ncpu") || !strcmp(name, "hw.activecpu") || !strcmp(name, "hw.physicalcpu") ||
      !strcmp(name, "hw.logicalcpu")) {
    return out_int(o, len, 1);
  }
  if (!strcmp(name, "hw.memsize") || !strcmp(name, "hw.physmem")) {
    return out_int(o, len, 2147483648LL);
  }
  if (!strcmp(name, "hw.cpufrequency") || !strcmp(name, "hw.cpufrequency_max")) {
    return out_int(o, len, 2340000000LL);
  }
  if (!strcmp(name, "hw.byteorder")) {
    return out_int(o, len, 1234);
  }
  if (!strcmp(name, "hw.pagesize")) {
    return out_int(o, len, 16384);
  }
  // ENOENT, as Darwin answers for unknown names
  *__error() = 2;
  return -1;
}

// Mach: one task, one thread; ports are names only
unsigned mach_host_self(void) {
  return 0x103;
}

unsigned mach_thread_self(void) {
  return 0x203;
}

int thread_policy_set(unsigned t, int flavor, void *info, unsigned n) {
  (void)t;
  (void)flavor;
  (void)info;
  (void)n;
  return 0;
}

const char *mach_error_string(int e) {
  return e ? "(os/kern) failure" : "(os/kern) successful";
}

void mach_error(const char *s, int e) {
  host_write(2, s, (int)strlen(s));
  host_write(2, " ", 1);
  const char *m = mach_error_string(e);
  host_write(2, m, (int)strlen(m));
  host_write(2, "\n", 1);
}

typedef void (*sig_t_)(int);
static sig_t_ handlers[32];

sig_t_ signal(int s, sig_t_ h) {
  if (s <= 0 || s >= 32) {
    *__error() = 22;
    return (sig_t_)-1;
  }
  sig_t_ o = handlers[s];
  handlers[s] = h;
  return o;
}

int pthread_setname_np(const char *n) {
  (void)n;
  return 0;
}

// ESRCH: no other threads exist
int _pthread_cancel(void *t) {
  (void)t;
  return 3;
}

// named semaphores: a counter per name; waiting on zero cannot block a single thread, so it reports EDEADLK
typedef struct sem {
  char name[32];
  int count, refs;
} sem;

static sem sems[32];

sem *sem_open(const char *name, int oflag, ...) {
  int mode_unused = 0;
  (void)mode_unused;
  unsigned init = 0;
  if (oflag & 0x200) {
    __builtin_va_list ap;
    __builtin_va_start(ap, oflag);
    (void)__builtin_va_arg(ap, int);
    init = __builtin_va_arg(ap, unsigned);
    __builtin_va_end(ap);
  }
  for (int i = 0; i < 32; i++) {
    if (sems[i].refs && !strncmp(sems[i].name, name, 31)) {
      if ((oflag & 0x200) && (oflag & 0x800)) {
        *__error() = 17;
        return (sem *)-1;
      }
      sems[i].refs++;
      return &sems[i];
    }
  }
  if (!(oflag & 0x200)) {
    *__error() = 2;
    return (sem *)-1;
  }
  for (int i = 0; i < 32; i++) {
    if (!sems[i].refs) {
      cpy(sems[i].name, name, 32);
      sems[i].count = (int)init;
      sems[i].refs = 1;
      return &sems[i];
    }
  }
  *__error() = 23;
  return (sem *)-1;
}

int sem_close(sem *s) {
  if (s && s->refs) {
    s->refs--;
  }
  return 0;
}

int sem_post(sem *s) {
  s->count++;
  return 0;
}

int _sem_wait(sem *s) {
  if (s->count > 0) {
    s->count--;
    return 0;
  }
  *__error() = 11;
  return -1;
}

// filesystems: the VFS is the only volume; getfsstat lists no mounted volumes (AIR asks it for removable
// storage)
int _getfsstat(void *buf, int size, int flags) {
  (void)buf;
  (void)size;
  (void)flags;
  return 0;
}

int pipe(int *fd) {
  (void)fd;
  return -1;
}

extern unsigned char __stack_high, __stack_low; /* wasm-ld symbols */

uintptr_t rt_stack_high(void) {
  return (uintptr_t)&__stack_high;
}

const unsigned char in6addr_any[16];

const char *inet_ntop(int af, const void *src, char *dst, unsigned size) {
  if (af != 2 || size < 16) {
    return 0;
  }
  const unsigned char *a = src;
  char *p = dst;
  for (int i = 0; i < 4; i++) {
    unsigned v = a[i];
    if (v >= 100) {
      *p++ = '0' + v / 100;
    }
    if (v >= 10) {
      *p++ = '0' + v / 10 % 10;
    }
    *p++ = '0' + v % 10;
    if (i < 3) {
      *p++ = '.';
    }
  }
  *p = 0;
  return dst;
}

// trace-fn pass (native/retarget/passes/TraceFn.cpp): function entry log when a module is retargeted with
// AIR_TRACE set
IMPORT("host_trace") void host_trace(const char *name);

void reflashed_trace(const char *name) {
  host_trace(name);
}

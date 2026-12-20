// The rest of the C library AIR's iOS build calls: strings, strtod (correctly rounded, through the host's number
// parser), rand, the float math wasm has no instruction for, atexit, and the Darwin process/system queries
// (uname, sysctlbyname, getrusage, Mach ports, POSIX named semaphores) answered for a single-threaded browser tab.
#include <stddef.h>
#include <stdint.h>
#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
IMPORT("host_parse_float") double host_parse_float(const char *s);
IMPORT("host_now") double host_now(void);
IMPORT("host_write") void host_write(int fd, const char *p, int n);
IMPORT("m_exp") double m_exp(double); IMPORT("m_log") double m_log(double); IMPORT("m_pow") double m_pow(double, double); IMPORT("m_atan2") double m_atan2(double, double);
void *malloc(size_t); void free(void *); size_t strlen(const char *); void *memcpy(void *, const void *, size_t); void *memset(void *, int, size_t);
int strncmp(const char *, const char *, size_t); int strcmp(const char *, const char *); int *__error(void);

// ---- strings
void bzero(void *p, size_t n) { memset(p, 0, n); }
char *strchr(const char *s, int c) { for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; } }
char *strrchr(const char *s, int c) { const char *r = 0; for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; } }
size_t strspn(const char *s, const char *a) { size_t n = 0; while (s[n] && strchr(a, s[n])) n++; return n; }
size_t strcspn(const char *s, const char *r) { size_t n = 0; while (s[n] && !strchr(r, s[n])) n++; return n; }
char *strstr(const char *h, const char *n) { size_t k = strlen(n); if (!k) return (char *)h; for (; *h; h++) if (*h == *n && !strncmp(h, n, k)) return (char *)h; return 0; }
char *strdup(const char *s) { size_t n = strlen(s) + 1; char *d = malloc(n); if (d) memcpy(d, s, n); return d; }
static int lc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
int strncasecmp(const char *a, const char *b, size_t n) {
  for (; n; n--, a++, b++) { int x = lc((unsigned char)*a), y = lc((unsigned char)*b); if (x != y || !x) return x - y; }
  return 0;
}
int strcasecmp(const char *a, const char *b) { return strncasecmp(a, b, (size_t)-1); }

// strtod: find the longest valid prefix (decimal, hex float, inf, nan), let the host convert it exactly
double strtod(const char *s, char **end) {
  const char *p = s; while (*p == ' ' || (*p >= '\t' && *p <= '\r')) p++;
  const char *st = p; if (*p == '+' || *p == '-') p++;
  const char *num = p; int digits = 0, hex = 0;
  if (!strncasecmp(p, "inf", 3)) { p += 3; if (!strncasecmp(p, "inity", 5)) p += 5; digits = 1; }
  else if (!strncasecmp(p, "nan", 3)) { p += 3; if (*p == '(') { const char *q = p + 1; while ((*q >= '0' && *q <= '9') || (lc(*q) >= 'a' && lc(*q) <= 'z') || *q == '_') q++; if (*q == ')') p = q + 1; } digits = 1; }
  else {
    if (p[0] == '0' && lc(p[1]) == 'x') { hex = 1; p += 2; }
    while ((*p >= '0' && *p <= '9') || (hex && lc(*p) >= 'a' && lc(*p) <= 'f')) { p++; digits++; }
    if (*p == '.') { p++; while ((*p >= '0' && *p <= '9') || (hex && lc(*p) >= 'a' && lc(*p) <= 'f')) { p++; digits++; } }
    if (digits && lc(*p) == (hex ? 'p' : 'e')) { const char *q = p + 1; if (*q == '+' || *q == '-') q++; if (*q >= '0' && *q <= '9') { while (*q >= '0' && *q <= '9') q++; p = q; } }
    if (hex && !digits) { p = num + 1; digits = 1; hex = 0; }   // "0x" alone parses as 0
  }
  if (!digits) { if (end) *end = (char *)s; return 0; }
  size_t n = (size_t)(p - st); char buf[128], *b = n < sizeof buf ? buf : malloc(n + 1);
  memcpy(b, st, n); b[n] = 0;
  double v;
  if (hex) {   // hex float: mantissa digits times 2^exp, exact for <= 13 hex digits, rounded beyond that by the scaling
    const char *q = b; int neg = *q == '-'; if (*q == '+' || *q == '-') q++; q += 2;
    double m = 0; int e = 0, frac = 0;
    for (; *q && lc(*q) != 'p'; q++) { if (*q == '.') { frac = 1; continue; } int d = *q <= '9' ? *q - '0' : lc(*q) - 'a' + 10; m = m * 16 + d; if (frac) e -= 4; }
    if (lc(*q) == 'p') { q++; int sg = 1, x = 0; if (*q == '-') { sg = -1; q++; } else if (*q == '+') q++; while (*q >= '0' && *q <= '9') x = x * 10 + (*q++ - '0'); e += sg * x; }
    v = m * m_pow(2, e); if (neg) v = -v;
  } else v = host_parse_float(b);
  if (b != buf) free(b);
  if (end) *end = (char *)p;
  if (v == __builtin_inf() || v == -__builtin_inf()) { if (lc(num[0]) != 'i') *__error() = 34; }   // ERANGE
  return v;
}
float strtof(const char *s, char **e) { return (float)strtod(s, e); }
double atof(const char *s) { return strtod(s, 0); }

// ---- rand: the BSD/Darwin linear congruential generator (Park-Miller as used by Darwin's rand)
static unsigned long rseed = 1;
void srand(unsigned s) { rseed = s; }
int rand(void) {   // Darwin libc: x = 16807 * x mod (2^31 - 1), seed 0 treated as 123459876
  long hi, lo, x = (long)(rseed % 0x7ffffffe) + 1;
  hi = x / 127773; lo = x % 127773; x = 16807 * lo - 2836 * hi; if (x < 0) x += 0x7fffffff;
  rseed = (unsigned long)x - 1; return (int)(rseed);
}

// ---- math
// (wasm has no instruction for these, so clang turns __builtin_ldexp / __builtin_round into calls to the libc
// function itself: they are written out here)
double scalbn(double x, int e) {   // x * 2^e in steps that stay normal, as musl does
  union { double d; unsigned long long u; } p;
  if (e > 1023) { x *= 0x1p1023; e -= 1023; if (e > 1023) { x *= 0x1p1023; e -= 1023; if (e > 1023) e = 1023; } }
  else if (e < -1022) { x *= 0x1p-1022 * 0x1p53; e += 1022 - 53; if (e < -1022) { x *= 0x1p-1022 * 0x1p53; e += 1022 - 53; if (e < -1022) e = -1022; } }
  p.u = (unsigned long long)(0x3ff + e) << 52; return x * p.d;
}
double ldexp(double x, int e) { return scalbn(x, e); }
long lrint(double x) { return (long)__builtin_rint(x); }
long lrintf(float x) { return (long)__builtin_rintf(x); }
float roundf(float x) { float t = __builtin_truncf(x); if (__builtin_fabsf(x - t) >= 0.5f) t += __builtin_copysignf(1.0f, x); return t; }   // halves away from 0
double round(double x) { double t = __builtin_trunc(x); if (__builtin_fabs(x - t) >= 0.5) t += __builtin_copysign(1.0, x); return t; }
double exp2(double x) { return m_pow(2, x); }
float exp2f(float x) { return (float)m_pow(2, x); }
float expf(float x) { return (float)m_exp(x); }
float logf(float x) { return (float)m_log(x); }
float powf(float a, float b) { return (float)m_pow(a, b); }
float atan2f(float y, float x) { return (float)m_atan2(y, x); }
double __exp10(double x) { return m_pow(10, x); }
double exp10(double x) { return m_pow(10, x); }
double log10(double x) { return m_log(x) / 2.302585092994046; }
double log2(double x) { return m_log(x) / 0.6931471805599453; }

// ---- exit handlers (run on exit(); the browser tab never exits, so they are kept for completeness)
static void (*exitfns[64])(void); static int nexit;
int atexit(void (*f)(void)) { if (nexit >= 64) return -1; exitfns[nexit++] = f; return 0; }
void fw_run_atexit(void) { while (nexit) exitfns[--nexit](); }

// ---- process and system information
typedef struct { char sysname[256], nodename[256], release[256], version[256], machine[256]; } utsname_;
static void cpy(char *d, const char *s, size_t n) { size_t k = strlen(s); if (k >= n) k = n - 1; memcpy(d, s, k); d[k] = 0; }
int uname(utsname_ *u) {
  memset(u, 0, sizeof *u);
  cpy(u->sysname, "Darwin", 256); cpy(u->nodename, "localhost", 256); cpy(u->release, "18.0.0", 256);
  cpy(u->version, "Darwin Kernel Version 18.0.0", 256); cpy(u->machine, "iPad7,3", 256); return 0;
}
unsigned getuid(void) { return 501; }
unsigned geteuid(void) { return 501; }
int getpid(void) { return 1; }
// struct rusage (armv7 Darwin): two timevals {long, int}, then 14 longs
int getrusage(int who, int32_t *r) {
  (void)who; memset(r, 0, 72); double ms = host_now();
  r[0] = (int32_t)(ms / 1000); r[1] = (int32_t)((ms - r[0] * 1000.0) * 1000); return 0;
}
static int out_str(void *o, size_t *len, const char *s) {
  size_t n = strlen(s) + 1; if (!o) { *len = n; return 0; } if (*len < n) { *__error() = 12; return -1; } memcpy(o, s, n); *len = n; return 0;
}
static int out_int(void *o, size_t *len, int64_t v) {
  if (!o) { *len = *len >= 8 ? 8 : 4; return 0; }
  if (*len >= 8) { memcpy(o, &v, 8); *len = 8; } else if (*len >= 4) { int32_t w = (int32_t)v; memcpy(o, &w, 4); *len = 4; } else { *__error() = 12; return -1; }
  return 0;
}
int sysctlbyname(const char *name, void *o, size_t *len, void *nw, size_t nlen) {
  (void)nw; (void)nlen;
  if (!strcmp(name, "hw.machine")) return out_str(o, len, "iPad7,3");
  if (!strcmp(name, "hw.model")) return out_str(o, len, "J207AP");
  if (!strcmp(name, "kern.osversion")) return out_str(o, len, "16A366");
  if (!strcmp(name, "kern.osrelease")) return out_str(o, len, "18.0.0");
  if (!strcmp(name, "kern.ostype")) return out_str(o, len, "Darwin");
  if (!strcmp(name, "kern.hostname")) return out_str(o, len, "localhost");
  if (!strcmp(name, "hw.ncpu") || !strcmp(name, "hw.activecpu") || !strcmp(name, "hw.physicalcpu") || !strcmp(name, "hw.logicalcpu")) return out_int(o, len, 1);
  if (!strcmp(name, "hw.memsize") || !strcmp(name, "hw.physmem")) return out_int(o, len, 2147483648LL);
  if (!strcmp(name, "hw.cpufrequency") || !strcmp(name, "hw.cpufrequency_max")) return out_int(o, len, 2340000000LL);
  if (!strcmp(name, "hw.byteorder")) return out_int(o, len, 1234);
  if (!strcmp(name, "hw.pagesize")) return out_int(o, len, 16384);
  *__error() = 2; return -1;   // ENOENT, as Darwin answers for unknown names
}
// Mach: one task, one thread; ports are names only
unsigned mach_host_self(void) { return 0x103; }
unsigned mach_thread_self(void) { return 0x203; }
int thread_policy_set(unsigned t, int flavor, void *info, unsigned n) { (void)t; (void)flavor; (void)info; (void)n; return 0; }
const char *mach_error_string(int e) { return e ? "(os/kern) failure" : "(os/kern) successful"; }
void mach_error(const char *s, int e) { host_write(2, s, (int)strlen(s)); host_write(2, " ", 1); const char *m = mach_error_string(e); host_write(2, m, (int)strlen(m)); host_write(2, "\n", 1); }
typedef void (*sig_t_)(int);
static sig_t_ handlers[32];
sig_t_ signal(int s, sig_t_ h) { if (s <= 0 || s >= 32) { *__error() = 22; return (sig_t_)-1; } sig_t_ o = handlers[s]; handlers[s] = h; return o; }
int pthread_setname_np(const char *n) { (void)n; return 0; }
int _pthread_cancel(void *t) { (void)t; return 3; }   // ESRCH: no other threads exist
int _pthread_cond_timedwait(void *c, void *m, const void *ts) { (void)c; (void)m; (void)ts; return 60; }   // ETIMEDOUT: nothing else can signal

// named semaphores: a counter per name; waiting on zero cannot block a single thread, so it reports EDEADLK
typedef struct sem { char name[32]; int count, refs; } sem;
static sem sems[32];
sem *sem_open(const char *name, int oflag, ...) {
  int mode_unused = 0; (void)mode_unused; unsigned init = 0;
  if (oflag & 0x200) { __builtin_va_list ap; __builtin_va_start(ap, oflag); (void)__builtin_va_arg(ap, int); init = __builtin_va_arg(ap, unsigned); __builtin_va_end(ap); }
  for (int i = 0; i < 32; i++) if (sems[i].refs && !strncmp(sems[i].name, name, 31)) { if ((oflag & 0x200) && (oflag & 0x800)) { *__error() = 17; return (sem *)-1; } sems[i].refs++; return &sems[i]; }
  if (!(oflag & 0x200)) { *__error() = 2; return (sem *)-1; }
  for (int i = 0; i < 32; i++) if (!sems[i].refs) { cpy(sems[i].name, name, 32); sems[i].count = (int)init; sems[i].refs = 1; return &sems[i]; }
  *__error() = 23; return (sem *)-1;
}
int sem_close(sem *s) { if (s && s->refs) s->refs--; return 0; }
int sem_unlink(const char *n) { (void)n; return 0; }
int sem_post(sem *s) { s->count++; return 0; }
int sem_trywait(sem *s) { if (s->count > 0) { s->count--; return 0; } *__error() = 35; return -1; }
int _sem_wait(sem *s) { if (s->count > 0) { s->count--; return 0; } *__error() = 11; return -1; }
int sem_wait(sem *s) { return _sem_wait(s); }

// filesystems: the VFS is the only volume; getfsstat lists no mounted volumes (AIR asks it for removable storage)
int _getfsstat(void *buf, int size, int flags) { (void)buf; (void)size; (void)flags; return 0; }
int getfsstat(void *buf, int size, int flags) { return _getfsstat(buf, size, flags); }

// ---- C++ runtime pieces libc++ headers expect (built without exceptions: a throw ends the program with its message)
static void die(const char *what) { host_write(2, what, (int)strlen(what)); host_write(2, "\n", 1); __builtin_trap(); }
// const member functions: they take this; ARM C++ ABI constructors and destructors return this
void _ZNKSt3__120__vector_base_commonILb1EE20__throw_length_errorEv(const void *self) { (void)self; die("vector: length_error"); }
void _ZNKSt3__120__vector_base_commonILb1EE20__throw_out_of_rangeEv(const void *self) { (void)self; die("vector: out_of_range"); }
typedef struct { void *vptr; const char *msg; } logic_error_;
logic_error_ *_ZNSt11logic_errorC2EPKc(logic_error_ *e, const char *m) { e->msg = m; return e; }
logic_error_ *_ZNSt12length_errorD1Ev(logic_error_ *e) { return e; }
void *__cxa_allocate_exception(size_t n) { return malloc(n + 16); }
void __cxa_throw(void *obj, void *type, void (*dtor)(void *)) { (void)type; (void)dtor; logic_error_ *e = obj; die(e && e->msg ? e->msg : "C++ exception thrown"); }

// trace-fn pass (tools/air/TraceFn.cpp): function entry log when a module is retargeted with AIR_TRACE set
IMPORT("host_trace") void host_trace(const char *name);
void air_trace(const char *name) { host_trace(name); }

/* CorePlayer::IsValidDepthStencil(bool): any enableDepthAndStencil is accepted, as in the browser player (the
   drawable always has depth and stencil: <depthAndStencil>true</depthAndStencil> in the bundle's descriptor) */
_Bool _ZNK10CorePlayer19IsValidDepthStencilEb(void *self, _Bool want) { (void)self; (void)want; return 1; }

// ---- sockets: a page cannot open TCP or UDP connections, so name lookups and connections fail the way they do on a
// machine with no network (Socket and XMLSocket get their ioError, NetConnection its Connect.Failed)
// (Darwin values: EAI_NONAME 8, ECONNREFUSED 61, ENOTSOCK 38)
struct addrinfo;
int getaddrinfo(const char *host, const char *serv, const struct addrinfo *hints, struct addrinfo **res) { (void)host; (void)serv; (void)hints; if (res) *res = 0; return 8; }
void freeaddrinfo(struct addrinfo *a) { (void)a; }
int socket(int d, int t, int p) { (void)d; (void)t; (void)p; *__error() = 61; return -1; }
int connect_(int s, const void *a, unsigned n) __asm__("_connect");
int connect_(int s, const void *a, unsigned n) { (void)s; (void)a; (void)n; *__error() = 61; return -1; }
int setsockopt(int s, int l, int o, const void *v, unsigned n) { (void)s; (void)l; (void)o; (void)v; (void)n; *__error() = 38; return -1; }
int getsockopt(int s, int l, int o, void *v, unsigned *n) { (void)s; (void)l; (void)o; (void)v; (void)n; *__error() = 38; return -1; }
int getsockname_(int s, void *a, unsigned *n) __asm__("_getsockname");
int getsockname_(int s, void *a, unsigned *n) { (void)s; (void)a; (void)n; *__error() = 38; return -1; }
long send_(int s, const void *b, unsigned long n, int f) __asm__("_send");
long send_(int s, const void *b, unsigned long n, int f) { (void)s; (void)b; (void)n; (void)f; *__error() = 38; return -1; }
long recv_(int s, void *b, unsigned long n, int f) __asm__("_recv");
long recv_(int s, void *b, unsigned long n, int f) { (void)s; (void)b; (void)n; (void)f; *__error() = 38; return -1; }
long sendto_(int s, const void *b, unsigned long n, int f, const void *a, unsigned l) __asm__("_sendto");
long sendto_(int s, const void *b, unsigned long n, int f, const void *a, unsigned l) { (void)s; (void)b; (void)n; (void)f; (void)a; (void)l; *__error() = 38; return -1; }
long recvfrom_(int s, void *b, unsigned long n, int f, void *a, unsigned *l) __asm__("_recvfrom");
long recvfrom_(int s, void *b, unsigned long n, int f, void *a, unsigned *l) { (void)s; (void)b; (void)n; (void)f; (void)a; (void)l; *__error() = 38; return -1; }
int select_(int n, void *r, void *w, void *e, void *t) __asm__("_select");
int select_(int n, void *r, void *w, void *e, void *t) { (void)n; (void)r; (void)w; (void)e; (void)t; return 0; }
const char *inet_ntop(int af, const void *src, char *dst, unsigned size) {
  if (af != 2 || size < 16) return 0;
  const unsigned char *a = src; char *p = dst;
  for (int i = 0; i < 4; i++) { unsigned v = a[i]; if (v >= 100) *p++ = '0' + v / 100; if (v >= 10) *p++ = '0' + v / 10 % 10; *p++ = '0' + v % 10; if (i < 3) *p++ = '.'; }
  *p = 0; return dst;
}
int ioctl(int fd, unsigned long req, ...) { (void)fd; (void)req; *__error() = 38; return -1; }

/* cdecl import shims. Emulated stack: [esp]=return addr, [esp+4+4n]=arg n.  Pointers are wasm addresses. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <ctype.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <wchar.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "rt.h"

#define ARG(n) LD32(esp + 4 + 4 * (n))
#define PTR(n) ((void *)(unsigned long)ARG(n))
#define STR(n) ((const char *)(unsigned long)ARG(n))
#define RET(v) do { eax = (u32)(unsigned long)(v); } while (0)   /* RET name collides w/ rt.h: undef below */
#undef RET
#define RV(v) do { eax = (u32)(unsigned long)(v); } while (0)
static inline double DARG(int slot) { double d; __builtin_memcpy(&d, (void *)(unsigned long)(esp + 4 + 4 * slot), 8); return d; }
static inline float FARG(int slot) { float f; __builtin_memcpy(&f, (void *)(unsigned long)(esp + 4 + 4 * slot), 4); return f; }
#define FRET(v) FPUSH((double)(v))
__attribute__((import_module("env"), import_name("host_exit"), noreturn)) void host_exit(int);

static void call3(u32 fn, u32 a0, u32 a1, u32 a2) {
  esp -= 4; ST32(esp, a2); esp -= 4; ST32(esp, a1); esp -= 4; ST32(esp, a0); esp -= 4; ST32(esp, 0);
  call_ind(fn); esp += 12; /* callee's RET already popped the return slot */
}
int __wasilibc_register_preopened_fd(int fd, const char *path);
void rt_libc_init(void) { __wasilibc_register_preopened_fd(3, "/"); }
void imp___libc_start_main(void) {
  __wasilibc_register_preopened_fd(3, "/");
  u32 main_ = ARG(0), argc = ARG(1), argv = ARG(2), init = ARG(3);
  u32 envp = argv + 4 * (argc + 1);
  if (init) call3(init, argc, argv, envp);
  call3(main_, argc, argv, envp);
  host_exit(eax);
}
void imp_exit(void) { host_exit(ARG(0)); }
void imp__exit(void) { host_exit(ARG(0)); }
void imp_abort(void) { rt_trap("abort"); }
void imp___gmon_start__(void) {}
void imp___cxa_atexit(void) { RV(0); }

/* errno / tls */
static int x86_errno;
void imp___errno_location(void) { RV(&x86_errno); }
void imp____tls_get_addr(void) { u32 p = ARG(0); RV(gs_base + LD32(p + 4)); }

/* memory */
void imp_malloc(void) { RV(malloc(ARG(0))); }
void imp_free(void) { free(PTR(0)); }
void imp_realloc(void) { RV(realloc(PTR(0), ARG(1))); }
void imp_valloc(void) { RV(aligned_alloc(4096, (ARG(0) + 4095) & ~4095u)); }
void imp_memcpy(void) { RV(memcpy(PTR(0), PTR(1), ARG(2))); }
void imp_memmove(void) { RV(memmove(PTR(0), PTR(1), ARG(2))); }
void imp_memset(void) { RV(memset(PTR(0), ARG(1), ARG(2))); }
void imp_memchr(void) { RV(memchr(PTR(0), ARG(1), ARG(2))); }
__attribute__((import_module("env"), import_name("host_log"))) void host_log(const char *s);
void jd_note(u32, u32, u32);
/* Anonymous mmap (Session 56). Regions come from aligned_alloc and are tracked here, one bit per 4 KB page for "mapped" and for "not zeroed yet":
   - munmap clears the mapped bits and frees the block once no page is mapped (it used to be a no-op, so every released MMgc region leaked);
   - a PROT_NONE reservation is not memset (MMgc reserves big regions and commits pieces with MAP_FIXED, which zeroes them; mprotect to a
     non-zero prot zeroes pages that were never zeroed), so reserved-but-uncommitted memory is never touched;
   - a hinted, non-MAP_FIXED PROT_NONE reservation that we cannot place at the hint fails (MMgc's reserveMemoryRegion releases a mapping
     that is not at the hint and retries without one; before, that probe allocated, zeroed and leaked the whole size). RT_MMAP_OLD=1 at
     compile time restores the old behaviour for A/B measurements. */
typedef struct { u32 base, len, npg; u8 *map, *dirty; } MReg;
static MReg *mreg; static int mreg_n, mreg_cap;
static u32 mm_live, mm_peak, mm_freed, mm_hintfail, mm_calls, mm_unmaps;
static int mreg_find(u32 a) { for (int i = 0; i < mreg_n; i++) if (a - mreg[i].base < mreg[i].len) return i; return -1; }
static void bits(u8 *b, u32 p0, u32 p1, int v) { for (u32 p = p0; p < p1; p++) { if (v) b[p >> 3] |= (u8)(1u << (p & 7)); else b[p >> 3] &= (u8)~(1u << (p & 7)); } }
static int bit(const u8 *b, u32 p) { return (b[p >> 3] >> (p & 7)) & 1; }
static void mreg_range(int i, u32 a, u32 len, u32 *p0, u32 *p1) { MReg *r = &mreg[i]; u32 e = a + len; if (e > r->base + r->len || e < a) e = r->base + r->len; *p0 = (a - r->base) >> 12; *p1 = (e - r->base + 4095) >> 12; }
static void mreg_zero_dirty(int i, u32 a, u32 len) { MReg *r = &mreg[i]; u32 p0, p1; mreg_range(i, a, len, &p0, &p1); for (u32 p = p0; p < p1; p++) if (bit(r->dirty, p)) { memset((void *)(unsigned long)(r->base + (p << 12)), 0, 4096); bits(r->dirty, p, p + 1, 0); } }
static void mreg_free(int i) { MReg *r = &mreg[i]; free((void *)(unsigned long)r->base); free(r->map); free(r->dirty); mm_live -= r->len; mm_freed += r->len; mreg[i] = mreg[--mreg_n]; }
u32 rt_mm_stat(int k) { switch (k) { case 0: return mm_live; case 1: return mm_peak; case 2: return mm_freed; case 3: return (u32)mreg_n; case 4: return mm_hintfail; case 5: return mm_calls; case 6: return mm_unmaps; default: return 0; } }
void imp_mmap(void) {
  u32 a = ARG(0), len = ARG(1), prot = ARG(2), fl = ARG(3); mm_calls++;
  { char b[96]; snprintf(b, sizeof b, "mmap addr=%x len=%x prot=%x flags=%x", a, len, prot, fl); host_log(b); }
  if ((fl & 0x10) && a) {   /* MAP_FIXED: (re)commit or decommit inside an earlier mapping */
#ifndef RT_MMAP_OLD
    int i = mreg_find(a); if (i >= 0) { u32 p0, p1; mreg_range(i, a, len, &p0, &p1); bits(mreg[i].map, p0, p1, 1);
      if ((fl & 0x20) && prot == 0) { bits(mreg[i].dirty, p0, p1, 1); RV(a); return; }   /* decommit (PROT_NONE): no memset, the next commit zeroes */
      if (fl & 0x20) bits(mreg[i].dirty, p0, p1, 0); }
#endif
    if (fl & 0x20) memset(PTR(0), 0, len); RV(a); return; }
  if (!(fl & 0x20) /*MAP_ANON*/) { RV(-1); return; }
#ifndef RT_MMAP_OLD
  if (a && prot == 0) { mm_hintfail++; RV(-1); return; }   /* hinted reservation: we cannot honour the address, fail before allocating */
#endif
  u32 sz = (len + 65535) & ~65535u; void *p = aligned_alloc(65536, sz);
  if (!p) { RV(-1); return; }
#ifndef RT_MMAP_OLD
  if (mreg_n == mreg_cap) { int nc = mreg_cap ? mreg_cap * 2 : 256; MReg *n = realloc(mreg, nc * sizeof *n); if (!n) { free(p); RV(-1); return; } mreg = n; mreg_cap = nc; }
  { MReg *r = &mreg[mreg_n++]; r->base = (u32)(unsigned long)p; r->len = sz; r->npg = sz >> 12; r->map = calloc((r->npg + 7) >> 3, 1); r->dirty = calloc((r->npg + 7) >> 3, 1);
    bits(r->map, 0, r->npg, 1); if (prot == 0) bits(r->dirty, 0, r->npg, 1); else memset(p, 0, len); }
  mm_live += sz; if (mm_live > mm_peak) mm_peak = mm_live;
#else
  memset(p, 0, len); mm_live += sz; if (mm_live > mm_peak) mm_peak = mm_live;
#endif
  RV(p); jd_note((u32)(unsigned long)p, len, prot);
}
void imp_munmap(void) {
#ifndef RT_MMAP_OLD
  u32 a = ARG(0), len = ARG(1); mm_unmaps++;
  int i = mreg_find(a);
  if (i >= 0) { MReg *r = &mreg[i]; u32 p0, p1; mreg_range(i, a, len, &p0, &p1); bits(r->map, p0, p1, 0); bits(r->dirty, p0, p1, 1);   /* a later MAP_FIXED/mprotect re-zeroes */
    u32 k = 0; while (k < r->npg && !bit(r->map, k)) k++; if (k == r->npg) mreg_free(i); }
#endif
  RV(0); }
void jd_note(u32, u32, u32);
void imp_mprotect(void) {
#ifndef RT_MMAP_OLD
  if (ARG(2)) { int i = mreg_find(ARG(0)); if (i >= 0) mreg_zero_dirty(i, ARG(0), ARG(1)); }   /* commit by mprotect of a reserved range: zero what the reservation skipped */
#endif
  jd_note(ARG(0), ARG(1), ARG(2)); RV(0); }

/* strings */
void imp_strlen(void) { RV(strlen(STR(0))); }
void imp_strnlen(void) { RV(strnlen(STR(0), ARG(1))); }
void imp_strcmp(void) { RV(strcmp(STR(0), STR(1))); }
void imp_strncmp(void) { RV(strncmp(STR(0), STR(1), ARG(2))); }
void imp_strcasecmp(void) { RV(strcasecmp(STR(0), STR(1))); }
void imp_strncasecmp(void) { RV(strncasecmp(STR(0), STR(1), ARG(2))); }
void imp_strcpy(void) { RV(strcpy(PTR(0), STR(1))); }
void imp_strncpy(void) { RV(strncpy(PTR(0), STR(1), ARG(2))); }
void imp_strcat(void) { RV(strcat(PTR(0), STR(1))); }
void imp_strchr(void) { RV(strchr(STR(0), ARG(1))); }
void imp_strrchr(void) { RV(strrchr(STR(0), ARG(1))); }
void imp_strstr(void) { RV(strstr(STR(0), STR(1))); }
static char *my_strcasestr(const char *h, const char *n) { size_t l = strlen(n); for (; *h; h++) if (!strncasecmp(h, n, l)) return (char *)h; return l ? 0 : (char *)h; }
void imp_strcasestr(void) { RV(my_strcasestr(STR(0), STR(1))); }
void imp_strdup(void) { RV(strdup(STR(0))); }
void imp_strndup(void) { RV(strndup(STR(0), ARG(1))); }
void imp_strtok(void) { RV(strtok(PTR(0), STR(1))); }
void imp_strtok_r(void) { RV(strtok_r(PTR(0), STR(1), PTR(2))); }
void imp_strtol(void) { RV(strtol(STR(0), PTR(1), ARG(2))); }
void imp_strtoul(void) { RV(strtoul(STR(0), PTR(1), ARG(2))); }
void imp_tolower(void) { RV(tolower(ARG(0))); }
void imp_isspace(void) { RV(isspace(ARG(0))); }
void imp_wcslen(void) { RV(wcslen(PTR(0))); }
void imp_wcscmp(void) { RV(wcscmp(PTR(0), PTR(1))); }
void imp_wmemcpy(void) { RV(wmemcpy(PTR(0), PTR(1), ARG(2))); }
void imp_wmemmove(void) { RV(wmemmove(PTR(0), PTR(1), ARG(2))); }
void imp_wmemset(void) { RV(wmemset(PTR(0), ARG(1), ARG(2))); }
void imp_wmemchr(void) { RV(wmemchr(PTR(0), ARG(1), ARG(2))); }
void imp_towlower_l(void) { RV(towlower(ARG(0))); }
void imp_towupper_l(void) { RV(towupper(ARG(0))); }
void imp_srand(void) { srand(ARG(0)); }
void imp_rand(void) { RV(rand()); }

/* qsort needs a callback into x86 code */
static u32 qs_cmp;
static int qs_tramp(const void *a, const void *b) {
  esp -= 4; ST32(esp, (u32)(unsigned long)b); esp -= 4; ST32(esp, (u32)(unsigned long)a); esp -= 4; ST32(esp, 0);
  call_ind(qs_cmp); esp += 8; return (int)eax;
}
void imp_qsort(void) { u32 save = qs_cmp; qs_cmp = ARG(3); qsort(PTR(0), ARG(1), ARG(2), qs_tramp); qs_cmp = save; }

/* math (doubles on stack, result in st0) */
#define M1(n) void imp_##n(void) { FRET(n(DARG(0))); }
#define M1F(n) void imp_##n(void) { FRET(n(FARG(0))); }
#define M2(n) void imp_##n(void) { FRET(n(DARG(0), DARG(2))); }
M1(sin) M1(cos) M1(tan) M1(acos) M1(asin) M1(atan) M1(exp) M1(log) M1(sqrt)
M1F(sqrtf) M1F(expf) M1F(logf) M1F(acosf)
M2(atan2) M2(pow) M2(fmod)
void imp_powf(void) { FRET(powf(FARG(0), FARG(1))); }
void imp_modf(void) { double ip; double f = modf(DARG(0), &ip); ST64(ARG(2), 0); stf64(ARG(2), ip); FRET(f); }
void imp_frexp(void) { int e; double f = frexp(DARG(0), &e); ST32(ARG(2), e); FRET(f); }
void imp_sincos(void) { double s, c; s = sin(DARG(0)); c = cos(DARG(0)); stf64(ARG(2), s); stf64(ARG(3), c); }
void imp_sincosf(void) { float x = FARG(0); stf32(ARG(1), sinf(x)); stf32(ARG(2), cosf(x)); }
void imp_lrint(void) { RV(lrint(DARG(0))); }

/* time */
void imp_time(void) { time_t t = time(0); if (ARG(0)) ST32(ARG(0), (u32)t); RV(t); }
/* Coarse guest clock: Flash reads the time ~70k times per frame (NOTES Session 38) and each read is a wasm->js call.
   Only every RT_CLK_N-th read per clock goes to the host; the others reuse the last value (stale by a few microseconds). */
#ifndef RT_CLK_N
#define RT_CLK_N 32
#endif
/* Session 56: the cached time is dropped whenever guest code resumes after time may have passed (a block/sleep returned, a host->guest
   call starts). Before, an idle thread could read a value many wakeups old, so Flash's frame timer computed its next deadline from a
   stale clock: perf.swf frame intervals had a 3.3-4 ms standard deviation and ~25 % of frames over 20 ms; now 1.1-2.5 ms. */
static unsigned rt_clk_n[2];
static void rt_clk_fresh(void) { rt_clk_n[0] = rt_clk_n[1] = 0; }
static void rt_clk(int id, struct timespec *ts) {
  static struct timespec c[2]; unsigned *n = rt_clk_n;
  if ((n[id]++ % RT_CLK_N) == 0) clock_gettime(id ? CLOCK_MONOTONIC : CLOCK_REALTIME, &c[id]);
  *ts = c[id];
}
void imp_gettimeofday(void) { struct timespec ts; rt_clk(0, &ts); if (ARG(0)) { ST32(ARG(0), ts.tv_sec); ST32(ARG(0) + 4, ts.tv_nsec / 1000); } RV(0); }
void imp_clock_gettime(void) { struct timespec ts; rt_clk(ARG(0) == 0 ? 0 : 1, &ts); ST32(ARG(1), ts.tv_sec); ST32(ARG(1) + 4, ts.tv_nsec); RV(0); }

/* ---- printf family with i386 va layout ---- */
static int x86_vformat(char *out, size_t cap, const char *f, u32 ap) {
  size_t n = 0;
#define PUT(c) do { if (n + 1 < cap) out[n] = (c); n++; } while (0)
  for (; *f; f++) {
    if (*f != '%') { PUT(*f); continue; }
    char spec[32]; int sl = 0; spec[sl++] = *f++;
    while (*f && strchr("-+ #0", *f)) spec[sl++] = *f++;
    if (*f == '*') { sl += snprintf(spec + sl, 8, "%d", (int)LD32(ap)); ap += 4; f++; } else while (isdigit(*f)) spec[sl++] = *f++;
    if (*f == '.') { spec[sl++] = *f++; if (*f == '*') { sl += snprintf(spec + sl, 8, "%d", (int)LD32(ap)); ap += 4; f++; } else while (isdigit(*f)) spec[sl++] = *f++; }
    int lng = 0;
    while (*f && strchr("hlLzjtq", *f)) { if (*f == 'l' || *f == 'q' || *f == 'j') lng++; if (*f == 'L') lng = 3; f++; }
    char c = *f; char tmp[512];
    if (!c) break;
    switch (c) {
      case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': {
        if (lng == 2) { u64 v = LD64(ap); ap += 8; strcpy(spec + sl, "ll"); sl += 2; spec[sl++] = c; spec[sl] = 0; snprintf(tmp, sizeof tmp, spec, (long long)v); }
        else { u32 v = LD32(ap); ap += 4; spec[sl++] = c; spec[sl] = 0; snprintf(tmp, sizeof tmp, spec, v); }
        break; }
      case 'c': { u32 v = LD32(ap); ap += 4; spec[sl++] = 'c'; spec[sl] = 0; snprintf(tmp, sizeof tmp, spec, v); break; }
      case 's': { const char *s = (const char *)(unsigned long)LD32(ap); ap += 4; if (!s) s = "(null)"; spec[sl++] = 's'; spec[sl] = 0; snprintf(tmp, sizeof tmp, spec, s); if (strlen(s) > 400) { for (const char *p = s; *p; p++) PUT(*p); continue; } break; }
      case 'p': { u32 v = LD32(ap); ap += 4; snprintf(tmp, sizeof tmp, "0x%x", v); break; }
      case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': {
        double d; if (lng == 3) { d = ld_m80(ap); ap += 12; } else { d = ldf64(ap); ap += 8; } spec[sl++] = c; spec[sl] = 0; snprintf(tmp, sizeof tmp, spec, d); break; }
      case '%': tmp[0] = '%'; tmp[1] = 0; break;
      case 'n': ap += 4; tmp[0] = 0; break;
      default: tmp[0] = c; tmp[1] = 0;
    }
    for (char *p = tmp; *p; p++) PUT(*p);
  }
  if (cap) out[n < cap ? n : cap - 1] = 0;
  return (int)n;
}
void imp_snprintf(void) { RV(x86_vformat(PTR(0), ARG(1), STR(2), esp + 16)); }
void imp_sprintf(void) { RV(x86_vformat(PTR(0), 0x7fffffff, STR(1), esp + 12)); }
void imp_vsnprintf(void) { RV(x86_vformat(PTR(0), ARG(1), STR(2), ARG(3))); }
void imp_vsprintf(void) { RV(x86_vformat(PTR(0), 0x7fffffff, STR(1), ARG(2))); }
void imp_printf(void) { static char b[4096]; x86_vformat(b, sizeof b, STR(0), esp + 8); RV(fputs(b, stdout) >= 0 ? (int)strlen(b) : -1); }
void imp_puts(void) { RV(puts(STR(0))); }
void imp_fprintf(void) { static char b[4096]; int n = x86_vformat(b, sizeof b, STR(1), esp + 12); u32 fp = ARG(0); (void)fp; fputs(b, stderr); RV(n); }
void imp_getenv(void) { RV(0); }
void imp_sysconf(void) { switch (ARG(0)) { case 30: RV(4096); break; case 84: case 83: RV(1); break; default: RV(-1); } }
void imp_getpid(void) { RV(1000); }
void imp_getuid(void) { RV(1000); }
void imp_geteuid(void) { RV(1000); }
void imp_uname(void) { RV(0); }
void imp_setlocale(void) { static char c[] = "C"; RV(ARG(1) ? c : c); }
void imp_gettext(void) { RV(ARG(0)); }
void imp_textdomain(void) { RV(ARG(0)); }
void imp_sigaction(void) { RV(0); }
void imp_signal(void) { RV(0); }
void imp_sigemptyset(void) { RV(0); }

/* pthread: single-threaded model */
#define P0(n) void imp_##n(void) { RV(0); }
P0(pthread_mutex_init) P0(pthread_mutex_destroy)
P0(pthread_mutexattr_init) P0(pthread_mutexattr_settype) P0(pthread_mutexattr_destroy)
P0(pthread_cond_init) P0(pthread_cond_destroy) P0(pthread_condattr_init) P0(pthread_condattr_setclock)
P0(pthread_attr_init) P0(pthread_attr_destroy) P0(pthread_attr_setdetachstate) P0(pthread_attr_setstacksize) P0(pthread_attr_setguardsize)

void imp_pthread_once(void) { u32 o = ARG(0), fn = ARG(1); if (!LD32(o)) { ST32(o, 1); esp -= 4; ST32(esp, 0); call_ind(fn); } RV(0); }
static u32 tsd[65][64]; static u32 tsd_n = 1; static int cur_slot;
void imp_pthread_key_create(void) { ST32(ARG(0), tsd_n++); RV(0); }
void imp_pthread_key_delete(void) { RV(0); }
void imp_pthread_getspecific(void) { RV(tsd[cur_slot][ARG(0) & 63]); }
static u32 stk_key, stk_pend; /* TSD key MMgc caches its stack bounds under (the setspecific right after pthread_attr_getstack) */
void imp_pthread_setspecific(void) { if (stk_pend) { stk_key = (ARG(0) & 63) + 1; stk_pend = 0; } tsd[cur_slot][ARG(0) & 63] = ARG(1); RV(0); }

void rt_log_import(const char *); /* ---- restartable cooperative threads ----
   A thread runs on its own x86 stack. When it would block (cond wait / sleep) it is aborted by a wasm trap that
   the host catches; it is restarted from its entry point later. Worker loops keep their state in memory, so a restart
   resumes at the loop head. The main thread's own blocking calls run all pending threads once instead. */
__attribute__((import_module("env"), import_name("host_try"))) int host_try(void);
typedef struct { u32 fn, arg, sp, done; } Thr;
static Thr thr[64]; static int nthr, cur_thr = -1, in_sched, thr_blocked;
/* ---- JSPI coroutine threads (PPAPI build; enabled by rt_set_jspi(1)) ----
   Every guest thread and every host->guest call is a JSPI coroutine (own wasm stack). Blocking primitives are Suspending imports
   (host_block); the CPU registers, wasm shadow stack pointer and setjmp state are saved/restored around each suspension. */
__attribute__((import_module("env"), import_name("host_block"))) int host_block(u32 key, int ms);
__attribute__((import_module("env"), import_name("host_wake"))) void host_wake(u32 key, int n);
__attribute__((import_module("env"), import_name("host_spawn"))) void host_spawn(int idx);
u32 rt_sj_get(void); void rt_sj_set(u32);
#define GET_SP() ({ u32 r_; __asm__ volatile("global.get __stack_pointer\n\tlocal.set %0" : "=r"(r_)); r_; })
#define SET_SP(v) __asm__ volatile("local.get %0\n\tglobal.set __stack_pointer" : : "r"(v))
#define JOINKEY 0x70000000u
static int jspi; static u32 co_ctr = 1, cur_id = 1;
void rt_set_jspi(int v) { jspi = v; }
int rt_is_main(void) { return cur_slot == 0; }
typedef struct { u32 r[8], sp, sj, id; int slot; } Ctx;
static void ctx_save(Ctx *c) { c->r[0] = eax; c->r[1] = ecx; c->r[2] = edx; c->r[3] = ebx; c->r[4] = esp; c->r[5] = ebp; c->r[6] = esi; c->r[7] = edi; c->sp = GET_SP(); c->sj = rt_sj_get(); c->id = cur_id; c->slot = cur_slot; }
static void ctx_load(Ctx *c) { SET_SP(c->sp); eax = c->r[0]; ecx = c->r[1]; edx = c->r[2]; ebx = c->r[3]; esp = c->r[4]; ebp = c->r[5]; esi = c->r[6]; edi = c->r[7]; rt_sj_set(c->sj); cur_id = c->id; cur_slot = c->slot; }
static int jblock(u32 key, int unused, int ms) { Ctx c; ctx_save(&c); int r = host_block(key, ms); ctx_load(&c); rt_clk_fresh(); return r; }
/* PPB_URLLoader fetch (ppb_shim.c): a Suspending import like host_block, so the CPU registers / shadow stack / setjmp state must survive the suspension
   (other coroutines and the pump run meanwhile; without this the page crashed right after the fetch resolved). */
__attribute__((import_module("env"), import_name("host_fetch"))) int host_fetch(const char *url, u32 *out);
__attribute__((import_module("env"), import_name("host_jit"))) u32 host_jit(u32 t);
u32 rt_host_jit(u32 t) { Ctx c; ctx_save(&c); u32 r = host_jit(t); ctx_load(&c); return r; }   /* NanoJIT->wasm translation (web/jit.js) may suspend (async compile) */
int rt_host_fetch(const char *url, u32 *out) { Ctx c; ctx_save(&c); int r = host_fetch(url, out); ctx_load(&c); return r; }
typedef struct { u32 addr, owner, count; } Mx;
static Mx mx[16384]; static int mxwait;
static Mx *mxf(u32 a) { u32 h = ((a >> 2) * 2654435761u) >> 18; for (int i = 0; i < 16384; i++) { Mx *m = &mx[(h + i) & 16383]; if (m->addr == a || !m->addr) { m->addr = a; return m; } } return 0; }
static void mx_lock(u32 a, u32 cnt) { Mx *m = mxf(a); if (!m) return; while (m->count && m->owner != cur_id) { mxwait++; jblock(a, 0, -1); mxwait--; } m->owner = cur_id; m->count += cnt; }
static u32 mx_release_all(u32 a) { Mx *m = mxf(a); if (!m || m->owner != cur_id) return 0; u32 c = m->count; m->count = 0; m->owner = 0; if (mxwait) host_wake(a, -1); return c; }
void imp_pthread_mutex_lock(void) { if (jspi) mx_lock(ARG(0), 1); RV(0); }
void imp_pthread_mutex_trylock(void) { if (jspi) { Mx *m = mxf(ARG(0)); if (m && m->count && m->owner != cur_id) { RV(16); return; } mx_lock(ARG(0), 1); } RV(0); }
void imp_pthread_mutex_unlock(void) { if (jspi) { Mx *m = mxf(ARG(0)); if (m && m->count && m->owner == cur_id && --m->count == 0) { m->owner = 0; if (mxwait) host_wake(ARG(0), -1); } } RV(0); }
void imp_pthread_cond_signal(void) { if (jspi) host_wake(ARG(0), 1); RV(0); }
void imp_pthread_cond_broadcast(void) { if (jspi) host_wake(ARG(0), -1); RV(0); }
void imp_pthread_self(void) { RV(cur_slot ? 100 + cur_slot - 1 : 1); }
static int jcond(u32 cond, u32 mtx, int ms) { u32 c = mtx ? mx_release_all(mtx) : 0; int r = jblock(cond, 0, ms); if (mtx && c) mx_lock(mtx, c); return r; }
static int abs_ms(u32 ts) { struct timespec n; double t = LD32(ts) * 1000.0 + LD32(ts + 4) / 1e6; clock_gettime(CLOCK_REALTIME, &n); double d = t - (n.tv_sec * 1000.0 + n.tv_nsec / 1e6);
  if (d > 3.6e6 || d < -3.6e6) { clock_gettime(CLOCK_MONOTONIC, &n); d = t - (n.tv_sec * 1000.0 + n.tv_nsec / 1e6); if (d > 3.6e6 || d < -3.6e6) d = 100; } return d < 0 ? 0 : (int)d; }
typedef struct { u32 shadow; } Thj; static Thj thj[64];
void rt_thread_main(int idx) {
  Thr *t = &thr[idx]; cur_slot = idx + 1; cur_id = ++co_ctr; rt_sj_set(0); SET_SP(thj[idx].shadow + (512 << 10) - 64); esp = t->sp;
  call3(t->fn, t->arg, 0, 0); t->done = 1; host_wake(JOINKEY + idx, -1);
}
static void rt_jspi_exit(void) { int i = cur_slot - 1; thr[i].done = 1; host_wake(JOINKEY + i, -1); jblock(0, 0, 1 << 30); }
static void jcreate(void) {
  u32 tid = ARG(0), fn = ARG(2), arg = ARG(3);
  if (nthr >= 64) { RV(11); return; }
  int idx = nthr++; u32 stk = (u32)(unsigned long)aligned_alloc(16, 1 << 20);
  thr[idx].fn = fn; thr[idx].arg = arg; thr[idx].sp = stk + (1 << 20) - 64; thr[idx].done = 0; thj[idx].shadow = (u32)(unsigned long)aligned_alloc(16, 512 << 10);
  if (tid) ST32(tid, 100 + idx);
  { char b[96]; snprintf(b, 96, "jspi pthread_create ret=%x fn=%x arg=%x idx=%d", LD32(esp), fn, arg, idx); host_log(b); }
  Ctx c; ctx_save(&c); host_spawn(idx); ctx_load(&c); RV(0);
}
/* host -> guest call entry: runs fn on a fresh x86 + shadow stack as its own coroutine. kind 0: guest function with nargs stack args; 1: rt_ppb_pump */
int rt_ppb_pump(void); const char *rt_ppb_invoke_run(const char *xml); u32 rt_lc_run(int kind, u32 p, u32 n);
static u32 hcs[64]; /* live host-call x86 stacks (base, 1 MB each) so pthread_attr_getstack reports the real bounds */
static void hcs_set(u32 o, u32 n) { for (int i = 0; i < 64; i++) if (hcs[i] == o) { hcs[i] = n; return; } }
u32 rt_host_call(int kind, u32 fn, int nargs, u32 a0, u32 a1, u32 a2, u32 a3) {
  u32 sp0 = GET_SP(), sx = (u32)(unsigned long)aligned_alloc(16, 1 << 20), sh = (u32)(unsigned long)aligned_alloc(16, 1 << 20), r = 0, a[4] = { a0, a1, a2, a3 };
  rt_clk_fresh(); hcs_set(0, sx); u32 old_stk = stk_key ? tsd[0][stk_key - 1] : 0; if (stk_key) tsd[0][stk_key - 1] = 0; /* host-call stacks are not slot 0's stack: recompute the cached bounds */
  cur_slot = 0; cur_id = ++co_ctr; rt_sj_set(0); SET_SP(sh + (1 << 20) - 64); esp = sx + (1 << 20) - 64;
  if (kind == 0) { for (int i = nargs - 1; i >= 0; i--) { esp -= 4; ST32(esp, a[i]); } esp -= 4; ST32(esp, 0); call_ind(fn); r = eax; }
  else if (kind == 1) r = rt_ppb_pump();
  else if (kind == 2) r = (u32)(unsigned long)rt_ppb_invoke_run((const char *)(unsigned long)fn);   /* page -> AS3 ExternalInterface call (ppb_shim.c) */
  else if (kind >= 3 && kind <= 5) r = rt_lc_run(kind, fn, (u32)nargs);   /* LocalConnection bridge (ppb_shim.c) */
  SET_SP(sp0); if (stk_key) tsd[0][stk_key - 1] = old_stk; hcs_set(sx, 0); free((void *)(unsigned long)sx); free((void *)(unsigned long)sh); return r;
}
void rt_thread_body(void) { Thr *t = &thr[cur_thr]; call3(t->fn, t->arg, 0, 0); t->done = 1; }
void rt_thread_abort(void);
static void run_thread(int i) {
  u32 sv[8] = { eax, ecx, edx, ebx, esp, ebp, esi, edi }; int prev = cur_thr; cur_thr = i; thr_blocked = 0;
  esp = thr[i].sp; host_try(); cur_thr = prev; { char bb[64]; snprintf(bb, 64, "slice end thr %d done=%d blocked=%d", i, (int)thr[i].done, thr_blocked); host_log(bb); }
  eax = sv[0]; ecx = sv[1]; edx = sv[2]; ebx = sv[3]; esp = sv[4]; ebp = sv[5]; esi = sv[6]; edi = sv[7];
  if (!thr[i].done && !thr_blocked) { char b[64]; snprintf(b, 64, "thread %d crashed", i); host_log(b); thr[i].done = 1; }
}
void rt_run_threads(void);
static void run_threads(void) { rt_run_threads(); }
void rt_run_threads(void) {
  if (cur_thr >= 0 || in_sched) return; in_sched = 1;
  for (int i = 0; i < nthr; i++) if (!thr[i].done) run_thread(i);
  in_sched = 0;
}
void rt_block(void);
/* returns only on the main thread */
static void block_here(void) { if (jspi) { jblock(0, 0, 0); return; } if (cur_thr >= 0) { char bb[64]; snprintf(bb, 64, "block thr %d ret=%x", cur_thr, LD32(esp)); host_log(bb); thr_blocked = 1; rt_thread_abort(); } run_threads(); }
void rt_block(void) { block_here(); }
void imp_usleep(void) { if (jspi) { jblock(0, 0, (int)(ARG(0) / 1000)); RV(0); return; } block_here(); RV(0); }
void imp_sleep(void) { if (jspi) { jblock(0, 0, (int)(ARG(0) * 1000)); RV(0); return; } block_here(); RV(0); }
void imp_nanosleep(void) { if (jspi) { u32 t = ARG(0); jblock(0, 0, (int)(LD32(t) * 1000 + LD32(t + 4) / 1000000)); RV(0); return; } block_here(); RV(0); }
/* spinlock retry hook (tools/spinpatch.py): the lock holder may be a suspended coroutine, so let others run */
void rt_spin_yield(void) { if (jspi) jblock(0, 0, 0); else block_here(); }
void rt_sleep_ms(int ms) { if (jspi) jblock(0, 0, ms); else block_here(); }
void imp_sched_yield(void) { block_here(); RV(0); }
void imp_pthread_cond_wait(void) { if (jspi) { jcond(ARG(0), ARG(1), -1); RV(0); return; } block_here(); RV(0); }
void imp_pthread_cond_timedwait(void) { if (jspi) { RV(jcond(ARG(0), ARG(1), abs_ms(ARG(2)))); return; } block_here(); RV(110); }
void imp_pthread_create(void) {
  if (jspi) { jcreate(); return; }
  u32 tid = ARG(0), fn = ARG(2), arg = ARG(3);
  if (nthr >= 64) { RV(11); return; }
  u32 stk = (u32)(unsigned long)aligned_alloc(16, 1 << 20);
  thr[nthr].fn = fn; thr[nthr].arg = arg; thr[nthr].sp = stk + (1 << 20) - 64; thr[nthr].done = 0;
  if (tid) ST32(tid, 100 + nthr);
  { char b[64]; snprintf(b, 64, "pthread_create fn=%x arg=%x", fn, arg); host_log(b); }
  int idx = nthr++; run_thread(idx); RV(0);
}
void imp_pthread_join(void) { if (jspi) { int i = (int)ARG(0) - 100; if (i >= 0 && i < nthr) while (!thr[i].done) jblock(JOINKEY + i, 0, -1); RV(0); return; } run_threads(); RV(0); }
/* setjmp/longjmp: see sjlj.cpp */

/* ---- files: wasi-libc backed; stat results converted to i386 struct stat64 ---- */
static void fill_stat64(u32 p, const struct stat *s) {
  memset((void *)(unsigned long)p, 0, 96);
  ST32(p, (u32)s->st_dev); ST32(p + 12, (u32)s->st_ino);
  u32 mode = S_ISDIR(s->st_mode) ? 040755 : 0100644; ST32(p + 16, mode); ST32(p + 20, (u32)s->st_nlink);
  ST64(p + 44, (u64)s->st_size); ST32(p + 52, 4096); ST64(p + 56, ((u64)s->st_size + 511) / 512);
  ST32(p + 64, (u32)(s->st_atim.tv_nsec ? s->st_atim.tv_sec : s->st_atim.tv_sec)); ST32(p + 72, (u32)s->st_mtim.tv_sec); ST32(p + 80, (u32)s->st_ctim.tv_sec);
  ST64(p + 88, (u64)s->st_ino);
}
static void do_stat(const char *path, u32 buf, int follow) { struct stat st; int r = stat(path, &st); fprintf(stderr, "[stat %s -> %d]\n", path, r); if (r == 0) fill_stat64(buf, &st); RV(r); }
void imp___xstat64(void) { do_stat(STR(1), ARG(2), 1); }
void imp___xstat(void) { do_stat(STR(1), ARG(2), 1); }
void imp___lxstat64(void) { do_stat(STR(1), ARG(2), 0); }
/* in-memory VFS file handles (ppb_shim.c, PPB_Flash_File_ModuleLocal) */
extern int vfs_isfd(int) __attribute__((weak)); extern long vfs_rw(int, void *, unsigned long, int) __attribute__((weak)); extern long vfs_seek(int, long long, int) __attribute__((weak)); extern long vfs_size(int) __attribute__((weak)); extern int vfs_close(int) __attribute__((weak)); extern FILE *vfs_fdopen(int, const char *) __attribute__((weak));
#define ISV(fd) (vfs_isfd && vfs_isfd(fd))
void imp___fxstat64(void) { struct stat st; int r; if (ISV(ARG(1))) { memset(&st, 0, sizeof st); st.st_mode = S_IFREG | 0644; st.st_size = vfs_size(ARG(1)); r = 0; } else r = fstat(ARG(1), &st); if (r == 0) fill_stat64(ARG(2), &st); RV(r); }
void imp_access(void) { struct stat st; RV(stat(STR(0), &st)); }
void imp_euidaccess(void) { struct stat st; RV(stat(STR(0), &st)); }
void imp_open(void) { int fl = ARG(1), wf = 0; if ((fl & 3) == 1) wf = O_WRONLY; else if ((fl & 3) == 2) wf = O_RDWR; else wf = O_RDONLY; if (fl & 0100) wf |= O_CREAT; if (fl & 01000) wf |= O_TRUNC; if (fl & 0200) wf |= O_EXCL; RV(open(STR(0), wf, 0644)); }
void imp_close(void) { RV(ISV(ARG(0)) ? vfs_close(ARG(0)) : close(ARG(0))); }
void imp_read(void) { RV(ISV(ARG(0)) ? vfs_rw(ARG(0), PTR(1), ARG(2), 0) : read(ARG(0), PTR(1), ARG(2))); }
void imp_write(void) { RV(ISV(ARG(0)) ? vfs_rw(ARG(0), PTR(1), ARG(2), 1) : write(ARG(0), PTR(1), ARG(2))); }
void imp_lseek(void) { RV(ISV(ARG(0)) ? vfs_seek(ARG(0), (s32)ARG(1), ARG(2)) : lseek(ARG(0), (s32)ARG(1), ARG(2))); }
void imp_unlink(void) { RV(unlink(STR(0))); }
void imp_mkdir(void) { RV(mkdir(STR(0), 0755)); }
void imp_fopen(void) { RV(fopen(STR(0), STR(1))); }
void imp_fopen64(void) { RV(fopen(STR(0), STR(1))); }
void imp_fclose(void) { RV(fclose(PTR(0))); }
void imp_fread(void) { RV(fread(PTR(0), ARG(1), ARG(2), PTR(3))); }
void imp_fwrite(void) { RV(fwrite(PTR(0), ARG(1), ARG(2), PTR(3))); }
void imp_fgets(void) { RV(fgets(PTR(0), ARG(1), PTR(2))); }
void imp_fgetc(void) { RV(fgetc(PTR(0))); }
void imp_getc(void) { RV(fgetc(PTR(0))); }
void imp_ungetc(void) { RV(ungetc(ARG(0), PTR(1))); }
void imp_feof(void) { RV(feof(PTR(0))); }
void imp_fseek(void) { RV(fseek(PTR(0), (s32)ARG(1), ARG(2))); }
void imp_fseeko64(void) { RV(fseeko(PTR(0), (long long)LD64(esp + 8), ARG(3))); }
void imp_ftell(void) { RV(ftell(PTR(0))); }
void imp_ftello64(void) { long long p = ftello(PTR(0)); eax = (u32)p; edx = (u32)(p >> 32); }
void imp_rewind(void) { rewind(PTR(0)); }
void imp_fflush(void) { RV(fflush(PTR(0))); }
void imp_fputs(void) { RV(fputs(STR(0), PTR(1))); }
void imp_fputc(void) { RV(fputc(ARG(0), PTR(1))); }
void imp_putc(void) { RV(fputc(ARG(0), PTR(1))); }
void imp_getcwd(void) { RV(getcwd(PTR(0), ARG(1))); }

/* no process spawning in a wasm sandbox: fail like a missing binary */
void imp_popen(void) { RV(0); }
void imp_pclose(void) { RV(-1); }
void imp_system(void) { RV(-1); }
void imp_fork(void) { RV(-1); }
void imp_execv(void) { RV(-1); }
void imp_execvp(void) { RV(-1); }

/* FILE* values for the stdio data symbols the player imports via the GOT */
u32 rt_stdout_ptr(void) { return (u32)(unsigned long)stdout; }
u32 rt_stderr_ptr(void) { return (u32)(unsigned long)stderr; }
u32 rt_stdin_ptr(void) { return (u32)(unsigned long)stdin; }
void imp_memcpy(void);
void imp_alphasort(void) { RV(0); }
void imp_pthread_cancel(void) { RV(0); }
/* fake native function addresses 0xf0000000+4k (GOT entries for imported functions/function-pointer variables) */
int rt_ppb_call(u32 t) __attribute__((weak)); int rt_npn_call(u32 t); int rt_curl_call(u32 t); int rt_alsa_call(u32 t); u32 rt_alsa_handle(void); u32 rt_alsa_sym(const char *);
int rt_native_call(u32 t) {
  if (t >= 0xf1000000u && t < 0xf1001000u) return rt_npn_call(t);
  if (t >= 0xf4000000u && t < 0xf4100000u && rt_ppb_call) return rt_ppb_call(t);
  if (t >= 0xf2000000u && t < 0xf2000100u) return rt_curl_call(t);
  if (t >= 0xf3000000u && t < 0xf3000400u) return rt_alsa_call(t);

  switch ((t - 0xf0000000u) / 4) {
    case 0: imp_memcpy(); break; case 1: imp_alphasort(); break; case 2: imp_pthread_cancel(); break;
    case 3: case 4: case 5: case 6: eax = 0; break;
    default: return 0;
  }
  esp += 4; return 1;
}

/* ---- locale (C locale only; handles are opaque zeroed blocks) ---- */
#include <wctype.h>
#include <time.h>
#include <ctype.h>
static u32 g_locale;
static u32 loc(void) { if (!g_locale) g_locale = (u32)(unsigned long)calloc(1, 256); return g_locale; }
void imp___newlocale(void) { RV(loc()); }
void imp_newlocale(void) { RV(loc()); }
void imp___duplocale(void) { RV(loc()); }
void imp_duplocale(void) { RV(loc()); }
void imp___freelocale(void) {}
void imp_freelocale(void) {}
void imp___uselocale(void) { RV(loc()); }
void imp___ctype_get_mb_cur_max(void) { RV(1); }
void imp___strcoll_l(void) { RV(strcmp(STR(0), STR(1))); }
void imp___wcscoll_l(void) { RV(wcscmp(PTR(0), PTR(1))); }
void imp_wcscoll_l(void) { RV(wcscmp(PTR(0), PTR(1))); }
void imp___strxfrm_l(void) { size_t n = strlen(STR(1)); if (ARG(2) > n) memcpy(PTR(0), STR(1), n + 1); RV(n); }
void imp___wcsxfrm_l(void) { size_t n = wcslen(PTR(1)); if (ARG(2) > n) memcpy(PTR(0), PTR(1), 4 * (n + 1)); RV(n); }
void imp___towlower_l(void) { RV(towlower(ARG(0))); }
void imp___towupper_l(void) { RV(towupper(ARG(0))); }
void imp___wctype_l(void) { RV(wctype(STR(0))); }
void imp___iswctype_l(void) { RV(iswctype(ARG(0), ARG(1))); }
void imp___strtod_l(void) { FRET(strtod(STR(0), PTR(1))); }
void imp___strtof_l(void) { FRET(strtof(STR(0), PTR(1))); }
void imp_strtold_l(void) { FRET(strtod(STR(0), PTR(1))); }
static const char *langinfo(u32 item) { return item == 14 ? "ANSI_X3.4-1968" : ""; }
void imp_nl_langinfo(void) { RV(langinfo(ARG(0))); }
void imp_nl_langinfo_l(void) { RV(langinfo(ARG(0))); }
void imp___nl_langinfo_l(void) { RV(langinfo(ARG(0))); }
void imp_localeconv(void) { static u32 lc[24]; static int init; if (!init) { init = 1; lc[0] = (u32)(unsigned long)"."; for (int i = 1; i < 10; i++) lc[i] = (u32)(unsigned long)""; memset((char *)lc + 40, 0xff, 14 * 1); } RV(lc); }
void imp___wcsftime_l(void) { RV(0); } void imp_wcsftime_l(void) { RV(0); }
void imp___strftime_l(void) { RV(0); }
void imp_strfmon(void) { RV(-1); }
void imp_swprintf(void) { RV(-1); }
/* ---- wide chars ---- */
void imp_btowc(void) { RV(ARG(0) < 128 ? ARG(0) : 0xffffffffu); }
void imp_wctob(void) { RV(ARG(0) < 128 ? ARG(0) : 0xffffffffu); }
void imp_mbrtowc(void) { RV(mbrtowc(PTR(0), STR(1), ARG(2), NULL)); }
void imp_wcrtomb(void) { RV(wcrtomb(PTR(0), ARG(1), NULL)); }
void imp_mbstowcs(void) { RV(mbstowcs(PTR(0), STR(1), ARG(2))); }
void imp_mbsrtowcs(void) { u32 sp = ARG(1); const char *s = (const char *)(unsigned long)LD32(sp); size_t r = mbsrtowcs(PTR(0), &s, ARG(2), NULL); ST32(sp, (u32)(unsigned long)s); RV(r); }
void imp_mbsnrtowcs(void) { u32 sp = ARG(1); const char *s = (const char *)(unsigned long)LD32(sp); size_t r = mbsnrtowcs(PTR(0), &s, ARG(2), ARG(3), NULL); ST32(sp, (u32)(unsigned long)s); RV(r); }
void imp_wcsnrtombs(void) { u32 sp = ARG(1); const wchar_t *s = (const wchar_t *)(unsigned long)LD32(sp); size_t r = wcsnrtombs(PTR(0), &s, ARG(2), ARG(3), NULL); ST32(sp, (u32)(unsigned long)s); RV(r); }
void imp_getwc(void) { RV(0xffffffffu); } void imp_putwc(void) { RV(0xffffffffu); } void imp_ungetwc(void) { RV(0xffffffffu); }
/* ---- time (UTC only; i386 time_t is 32-bit) ---- */
static u32 tmbuf[11];
static u32 fill_tm(const struct tm *t, u32 dst) { if (!t) return 0; int *w = (int *)(unsigned long)dst; w[0] = t->tm_sec; w[1] = t->tm_min; w[2] = t->tm_hour; w[3] = t->tm_mday; w[4] = t->tm_mon; w[5] = t->tm_year; w[6] = t->tm_wday; w[7] = t->tm_yday; w[8] = t->tm_isdst; ((u32 *)(unsigned long)dst)[9] = 0; ((u32 *)(unsigned long)dst)[10] = (u32)(unsigned long)"UTC"; return dst; }
static void do_gm(u32 out) { time_t tt = (s32)LD32(ARG(0)); struct tm t; gmtime_r(&tt, &t); RV(fill_tm(&t, out)); }
void imp_gmtime(void) { do_gm((u32)(unsigned long)tmbuf); }
void imp_localtime(void) { do_gm((u32)(unsigned long)tmbuf); }
void imp_gmtime_r(void) { do_gm(ARG(1)); }
void imp_localtime_r(void) { do_gm(ARG(1)); }
static void do_mk(void) { const int *w = (const int *)PTR(0); struct tm t = {0}; t.tm_sec = w[0]; t.tm_min = w[1]; t.tm_hour = w[2]; t.tm_mday = w[3]; t.tm_mon = w[4]; t.tm_year = w[5]; RV((u32)timegm(&t)); }
void imp_mktime(void) { do_mk(); } void imp_timegm(void) { do_mk(); }
/* ---- sandbox-failing system interfaces ---- */
#define FAIL(n) void imp_##n(void) { x86_errno = 38; RV(-1); }
#define FAILL(n) void imp_##n(void) { char b[64]; snprintf(b, 64, "libc stub called: " #n " -> ENOSYS"); host_log(b); x86_errno = 38; RV(-1); }
FAIL(bind) FAIL(connect) FAIL(socket) FAIL(send) FAIL(sendto) FAIL(recv) FAIL(recvfrom) FAIL(shutdown) FAIL(getsockopt) FAIL(setsockopt)
FAIL(getsockname) FAIL(getpeername) FAIL(getaddrinfo) FAIL(pipe) FAIL(dup2) FAIL(execlp) FAIL(waitpid) FAILL(semctl) FAILL(semget) FAILL(semop)
FAILL(shmctl) FAILL(shmdt) FAILL(shmget) FAILL(shmat) FAIL(quotactl) FAIL(scandir) FAIL(statvfs64) FAIL(readlink) FAIL(mkstemp) FAIL(chmod) FAIL(truncate) FAIL(chdir)
FAIL(inet_ntop) FAIL(ioctl) FAIL(select)
void imp_freeaddrinfo(void) {}
void imp_poll(void) { RV(0); }
void imp_fcntl(void) { RV(0); }
void imp_fdopen(void) { RV(ISV(ARG(0)) ? vfs_fdopen(ARG(0), STR(1)) : fdopen(ARG(0), STR(1))); }
void imp_opendir(void) { RV(0); } void imp_readdir(void) { RV(0); } void imp_closedir(void) { RV(0); }
void imp_setmntent(void) { RV(0); } void imp_getmntent(void) { RV(0); } void imp_endmntent(void) { RV(0); }
void imp_getpwuid(void) { RV(0); }
void imp_rename(void) { RV(rename(STR(0), STR(1))); }
void imp_rmdir(void) { RV(rmdir(STR(0))); }
void imp_gethostname(void) { strncpy(PTR(0), "localhost", ARG(1)); RV(0); }
void imp_getrlimit(void) { u32 p = ARG(1); ST32(p, 8u << 20); ST32(p + 4, 0xffffffffu); RV(0); }
void imp_getrusage(void) { memset(PTR(1), 0, 72); RV(0); }
void imp_sysinfo(void) { u32 p = ARG(0); memset(PTR(0), 0, 64); ST32(p + 16, 512u << 20); ST32(p + 20, 256u << 20); ST32(p + 52, 1); RV(0); }
void imp_sched_getaffinity(void) { memset(PTR(2), 0, ARG(1)); ST32(ARG(2), 1); RV(0); }
/* ---- more pthread (single-threaded) ---- */
void imp_pthread_attr_getstacksize(void) { ST32(ARG(1), 8u << 20); RV(0); }
void imp_pthread_attr_getguardsize(void) { ST32(ARG(1), 4096); RV(0); }
/* Real bounds of the stack containing esp: MMgc scans [sp, stack top) as a root, so a fake 8 MB top at 0x0f000000 made every
   thread scan ~235 MB per GC (Session 17). */
void imp_pthread_attr_getstack(void) {
  u32 lo = 0x0e800000, sz = 8u << 20;
  for (int i = 0; i < nthr; i++) { u32 hi = thr[i].sp + 64; if (esp <= hi && esp > hi - (1u << 20)) { lo = hi - (1u << 20); sz = 1u << 20; goto done; } }
  for (int i = 0; i < 64; i++) if (hcs[i] && esp >= hcs[i] && esp <= hcs[i] + (1u << 20)) { lo = hcs[i]; sz = 1u << 20; goto done; }
done: stk_pend = 1; ST32(ARG(1), lo); ST32(ARG(2), sz); RV(0);
}
void imp_pthread_getattr_np(void) { RV(0); }
void imp_pthread_detach(void) { RV(0); } void imp_pthread_kill(void) { RV(0); }
void imp_pthread_getschedparam(void) { ST32(ARG(1), 0); ST32(ARG(2), 0); RV(0); } void imp_pthread_setschedparam(void) { RV(0); }
void imp_pthread_exit(void) { if (jspi && cur_slot) { rt_jspi_exit(); } if (cur_thr >= 0) { thr[cur_thr].done = 1; __builtin_trap(); } host_exit(0); }
/* ---- sscanf: common subset ---- */
void imp_sscanf(void) {
  const char *s = STR(0), *f = STR(1); u32 ap = esp + 12; int n = 0, conv = 0;
  while (*f) {
    if (isspace((unsigned char)*f)) { while (isspace((unsigned char)*s)) s++; f++; continue; }
    if (*f != '%') { if (*s != *f) break; s++; f++; continue; }
    f++; int sup = 0, lng = 0, shrt = 0, w = 0; if (*f == '*') { sup = 1; f++; }
    while (isdigit((unsigned char)*f)) w = w * 10 + *f++ - '0';
    while (*f == 'l' || *f == 'h' || *f == 'L' || *f == 'z') { if (*f == 'l') lng++; if (*f == 'h') shrt++; f++; }
    char c = *f++; if (c == '%') { if (*s != '%') break; s++; continue; }
    if (c == 'n') { if (!sup) { ST32(LD32(ap), (u32)(s - STR(0))); ap += 4; } continue; }
    if (c != 'c' && c != '[') while (isspace((unsigned char)*s)) s++;
    if (!*s) { if (!conv) n = -1; break; }
    char *e = (char *)s;
    if (c == 'd' || c == 'i' || c == 'u' || c == 'x' || c == 'X') { long v = (c == 'u') ? (long)strtoul(s, &e, 10) : strtol(s, &e, c == 'x' || c == 'X' ? 16 : (c == 'i' ? 0 : 10)); if (e == s) break;
      if (!sup) { u32 d = LD32(ap); ap += 4; if (shrt) ST16(d, (u16)v); else ST32(d, (u32)v); n++; } }
    else if (c == 'f' || c == 'e' || c == 'g' || c == 'E') { double v = strtod(s, &e); if (e == s) break; if (!sup) { u32 d = LD32(ap); ap += 4; if (lng) { union { double d; u32 w[2]; } u = { v }; ST32(d, u.w[0]); ST32(d + 4, u.w[1]); } else { union { float f; u32 w; } u = { (float)v }; ST32(d, u.w); } n++; } }
    else if (c == 's') { while (*e && !isspace((unsigned char)*e) && (!w || e - s < w)) e++; if (!sup) { u32 d = LD32(ap); ap += 4; memcpy((void *)(unsigned long)d, s, e - s); ((char *)(unsigned long)d)[e - s] = 0; n++; } }
    else if (c == 'c') { int k = w ? w : 1; e = (char *)s + k; if (!sup) { u32 d = LD32(ap); ap += 4; memcpy((void *)(unsigned long)d, s, k); n++; } }
    else if (c == '[') { int neg = 0; if (*f == '^') { neg = 1; f++; } const char *st = f; if (*f == ']') f++; while (*f && *f != ']') f++; int len = f - st; if (*f) f++;
      while (*e && (!w || e - s < w)) { int in = 0; for (int i = 0; i < len; i++) { if (i + 2 < len && st[i + 1] == '-') { if (*e >= st[i] && *e <= st[i + 2]) in = 1; i += 2; } else if (*e == st[i]) in = 1; } if (in == neg) break; e++; }
      if (e == s) break; if (!sup) { u32 d = LD32(ap); ap += 4; memcpy((void *)(unsigned long)d, s, e - s); ((char *)(unsigned long)d)[e - s] = 0; n++; } }
    else break;
    s = e; conv++;
  }
  RV(n);
}

#define CURL_H 0xc0c0c001u
static const char *curl_names[] = { "curl_global_init", "curl_global_cleanup", "curl_easy_init", "curl_easy_cleanup", "curl_easy_reset", "curl_easy_setopt", "curl_easy_escape", "curl_easy_perform", "curl_easy_getinfo", "curl_slist_append", "curl_slist_free_all", "curl_multi_init", "curl_multi_cleanup", "curl_multi_fdset", "curl_multi_perform", "curl_multi_info_read", "curl_multi_add_handle", "curl_multi_remove_handle", "curl_formadd", "curl_formfree", 0 };
void imp_dlopen(void) { const char *n = (const char *)(unsigned long)ARG(0); char b[160]; snprintf(b, sizeof b, "dlopen %s", n ? n : "(null)"); host_log(b); RV(n && strstr(n, "libcurl") ? CURL_H : n && !strncmp(n, "libasound", 9) ? rt_alsa_handle() : 0); }
static int getenv_dbg(void) { return 1; }
void imp_dlsym(void) { const char *n = (const char *)(unsigned long)ARG(1); u32 r = 0; if (getenv_dbg()) { char b[160]; snprintf(b, sizeof b, "dlsym %x %s", ARG(0), n ? n : "(null)"); host_log(b); } if (ARG(0) == rt_alsa_handle() && n) r = rt_alsa_sym(n); else if (ARG(0) == CURL_H && n) for (int i = 0; curl_names[i]; i++) if (!strcmp(n, curl_names[i])) r = 0xf2000000u + 4 * i; RV(r); }
void imp_dlclose(void) { RV(0); }
int rt_curl_call(u32 t) {
  int i = (t - 0xf2000000u) / 4; if (i < 0 || i >= 20) return 0;
  switch (i) {
    case 2: case 9: case 11: RV((u32)(unsigned long)calloc(1, 64)); break;
    case 7: RV(7); break;
    case 14: ST32(ARG(1), 0); eax = 0; break;
    default: eax = 0;
  }
  esp += 4; return 1;
}

/* Session 34: CPUID emulation for the lifted plugin (see tools/cpuidpatch.py): Intel-like, MMX+SSE+SSE2, no SSE3+ so only the SSE2 paths are taken. */
void rt_cpuid(void) {
#ifdef RT_CPUID_SCALAR
  eax = ebx = ecx = edx = 0; return;  /* -DRT_CPUID_SCALAR: no features (Flash's scalar paths). Default since Session 39: MMX/SSE/SSE2 (faster after simdrelift + simdpromo, NOTES Session 37/39) */
#endif
  u32 leaf = eax;
  if (leaf == 0) { eax = 1; ebx = 0x756e6547; edx = 0x49656e69; ecx = 0x6c65746e; }
  else if (leaf == 1) { eax = 0x000106a5; ebx = 0x00010800; ecx = 0; edx = (1u<<0)|(1u<<4)|(1u<<8)|(1u<<15)|(1u<<23)|(1u<<24)|(1u<<25)|(1u<<26); }
  else if (leaf == 0x80000000u) { eax = 0x80000000u; ebx = ecx = edx = 0; }
  else { eax = ebx = ecx = edx = 0; }
}

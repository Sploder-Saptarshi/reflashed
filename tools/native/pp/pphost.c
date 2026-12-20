/* Native baseline host (Session 57): runs the original i386 libpepflashplayer.so (PPAPI Flash 32.0.0.403) headless, with the same
   PPB shim the WASM build uses (runtime/ppb_shim.c, built against tools/native/pp/rt.h), so native and WASM runs see the same browser side.
   Graphics3D/OpenGLES2 are hidden (rt_ppb_set_no3d), so Flash draws through Graphics2D; run the WASM build with &g2d=1 for the same path.

   PPB calls: every PPB function pointer the plugin gets is a 16-byte stub "push <fake address>; jmp nat_common". nat_common hands the caller's
   stack pointer to nat_ppb_entry(), which copies the return address and arguments onto this thread's scratch stack, sets the shim's esp to it and
   runs rt_ppb_call() under one global lock. The stub then returns eax/edx (and st0 for a double), popping the hidden struct-return pointer when
   the handler did. The shim calls back into the plugin with call_ind(), which drops the lock, calls the real function and takes the lock again.

   Usage: pphost <swf> [seconds] [width] [height]
   Env: WARM=s (skip the first s seconds in the frame stats, default 2), LOG=1 (shim log to stderr), SHOT=out.ppm (last frame),
        MEMLOG=ms (RSS samples). Prints one "native:" JSON line. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dlfcn.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include "rt.h"

__thread u32 nat_eax, nat_ecx, nat_edx, nat_ebx, nat_esp, nat_ebp, nat_esi, nat_edi;
__thread double nat_fret; __thread int nat_fset;
u32 nat_ppb_base;
static __thread u8 *sstack;   /* this thread's scratch stack for the shim */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t main_thr;

/* shim entry points (runtime/ppb_shim.c) */
int rt_ppb_call(u32 t); u32 rt_ppb_get_fn(void); int rt_ppb_pump(void); void rt_ppb_set_size(int w, int h, int dsf_milli); u32 rt_ppb_view(void);
u32 rt_ppb_doc_loader(const char *url); void rt_ppb_set_no3d(int on); void rt_ppb_trace(int on);
const char *rt_ppb_invoke_run(const char *xml); u32 rt_lc_run(int kind, u32 p, u32 n);

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }

/* ---- PPB stubs ---- */
struct nout { u32 eax, edx; double f; u32 mode; };
void nat_ppb_entry(u32 esp0, u32 addr, struct nout *o, u32 cebp) {
  pthread_mutex_lock(&mu);
  if (!sstack) { sstack = aligned_alloc(16, 1 << 20); nat_esp = 0; }
  u32 save = nat_esp, top = save ? save : (u32)(unsigned long)sstack + (1 << 20) - 64;
  u32 sp = (top - 256) & ~15u;
  memcpy((void *)(unsigned long)sp, (void *)(unsigned long)esp0, 96);   /* return address + 23 argument words */
  nat_esp = sp; nat_ebp = cebp; nat_fset = 0; nat_eax = 0; nat_edx = 0;   /* ebp: the caller's frame chain, for the shim's backtrace logs */
  rt_ppb_call(addr);
  o->eax = nat_eax; o->edx = nat_edx; o->f = nat_fret; o->mode = (nat_esp - sp == 8 ? 1 : 0) | (nat_fset ? 2 : 0);
  nat_esp = save;
  pthread_mutex_unlock(&mu);
}
__asm__(".text\n.globl nat_common\nnat_common:\n"
  "  push %ebp\n  mov %esp,%ebp\n  sub $48,%esp\n  and $-16,%esp\n"
  "  lea 8(%ebp),%eax\n  mov %eax,0(%esp)\n  mov 4(%ebp),%eax\n  mov %eax,4(%esp)\n  lea 16(%esp),%eax\n  mov %eax,8(%esp)\n  mov 0(%ebp),%eax\n  mov %eax,12(%esp)\n"
  "  call nat_ppb_entry\n"
  "  mov 32(%esp),%ecx\n  mov 16(%esp),%eax\n  mov 20(%esp),%edx\n  test $2,%ecx\n  jz 1f\n  fldl 24(%esp)\n1:\n"
  "  mov %ebp,%esp\n  pop %ebp\n  add $4,%esp\n  test $1,%ecx\n  jnz 2f\n  ret\n2:\n  ret $4\n"
/* u64 nat_callfn(u32 fn, u32 *args, u32 n): cdecl call with n stack words; esp is restored from ebp, so a callee that pops (ret $4) is fine */
  ".globl nat_callfn\nnat_callfn:\n"
  "  push %ebp\n  mov %esp,%ebp\n  push %esi\n  push %edi\n  push %ebx\n"
  "  mov 12(%ebp),%esi\n  mov 16(%ebp),%ecx\n  mov %ecx,%eax\n  shl $2,%eax\n  sub %eax,%esp\n  and $-16,%esp\n  mov %esp,%edi\n  cld\n  rep movsl\n"
  "  mov 8(%ebp),%eax\n  call *%eax\n"
  "  lea -12(%ebp),%esp\n  pop %ebx\n  pop %edi\n  pop %esi\n  pop %ebp\n  ret\n");
void nat_common(void); u64 nat_callfn(u32 fn, u32 *args, u32 n);
#define NSTUB (160 * 160 + 1)   /* PPB_MAXIF * PPB_NSLOT slots + PPB_GetInterface */
static void make_stubs(void) {
  u8 *p = mmap(0, NSTUB * 16, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (p == MAP_FAILED) { perror("mmap stubs"); exit(1); }
  nat_ppb_base = (u32)(unsigned long)p;
  for (int i = 0; i < NSTUB; i++) { u8 *s = p + 16 * i; u32 a = nat_ppb_base + 16 * i;
    s[0] = 0x68; memcpy(s + 1, &a, 4); s[5] = 0xe9; int32_t rel = (int32_t)((u32)(unsigned long)nat_common - (a + 10)); memcpy(s + 6, &rel, 4); }
}

/* shim -> plugin: the shim pushed the arguments and a zero return address at esp */
static int cblog;
void call_ind(u32 t) {
  if (cblog > 0) { cblog--; fprintf(stderr, "[cb] %x(%x, %x)\n", t, LD32(nat_esp + 4), LD32(nat_esp + 8)); }
  u32 a[16]; memcpy(a, (void *)(unsigned long)(nat_esp + 4), sizeof a);
  u32 save = nat_esp;
  pthread_mutex_unlock(&mu);
  u64 r = nat_callfn(t, a, 16);
  pthread_mutex_lock(&mu);
  nat_esp = save + 4; nat_eax = (u32)r; nat_edx = (u32)(r >> 32);
}
/* direct calls from main (lock not held) */
static u32 pcall(u32 fn, int n, ...) { u32 a[8] = {0}; __builtin_va_list ap; __builtin_va_start(ap, n); for (int i = 0; i < n; i++) a[i] = __builtin_va_arg(ap, u32); __builtin_va_end(ap); return (u32)nat_callfn(fn, a, 8); }

/* ---- host imports the shim expects ---- */
static int logon;
void host_log(const char *s) { if (logon) fprintf(stderr, "[pp] %s\n", s); }
static double t_start, *ft; static int nft, cft; static double t_green = -1; static const char *shot; static unsigned last_fb[1024 * 768]; static int last_w, last_h;
static long audio_frames; static int keepfb;
void host_present(const unsigned *fb, int w, int h) {
  double t = now_ms(); if (nft == cft) { cft = cft ? cft * 2 : 4096; ft = realloc(ft, cft * sizeof *ft); } ft[nft++] = t;
  unsigned c = fb[(h / 2) * 1024 + w / 2]; int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
  if (t_green < 0 && g > 150 && r < 60 && b < 60) t_green = t - t_start;
  if (shot || keepfb) { for (int y = 0; y < h; y++) memcpy(last_fb + y * 1024, fb + y * 1024, w * 4); last_w = w; last_h = h; }
}
void host_audio_write(const void *buf, int frames, int rate, int channels, int bytes) { audio_frames += frames; }
int host_font(int op, const char *css, const char *text, u32 a, u32 b) { return 0; }
u32 host_gl(const char *name, u32 argp) { return 0; }
int host_vfs(int op, int a, int b, int c) {
  if (op == 5) { if (logon) fprintf(stderr, "[trace] %.*s\n", b, (const char *)(long)a); return 0; }
  if (op == 10 || op == 11 || op == 14) return -1;   /* no network: URLLoader falls back to files next to the SWF */
  return 0;
}
int rt_host_fetch(const char *url, u32 *out) { return -2; }
int rt_is_main(void) { int r = pthread_equal(pthread_self(), main_thr) != 0; if (cblog > 0) fprintf(stderr, "[ismain] %d\n", r); return r; }
void rt_sleep_ms(int ms) { pthread_mutex_unlock(&mu); usleep(ms * 1000); pthread_mutex_lock(&mu); }
u32 rt_host_call(int kind, u32 fn, int nargs, u32 a0, u32 a1, u32 a2, u32 a3) {
  u32 a[4] = { a0, a1, a2, a3 }, r = 0;
  if (kind == 0) { for (int i = nargs - 1; i >= 0; i--) { nat_esp -= 4; ST32(nat_esp, a[i]); } nat_esp -= 4; ST32(nat_esp, 0); call_ind(fn); r = nat_eax; nat_esp += 4 * nargs; }
  else if (kind == 1) r = rt_ppb_pump();
  else if (kind == 2) r = (u32)(unsigned long)rt_ppb_invoke_run((const char *)(unsigned long)fn);
  else if (kind >= 3 && kind <= 5) r = rt_lc_run(kind, fn, (u32)nargs);
  return r;
}

/* The shim's Flash_File handlers hand out in-memory file descriptors (VFD_BASE..); the WASM build routes the plugin's libc calls on them to the shim
   (libc_shim.c imp_read ...). Natively the plugin calls glibc, so the same calls are interposed here (exported with -rdynamic). */
int vfs_isfd(int fd); long vfs_rw(int fd, void *buf, unsigned long n, int wr); long vfs_seek(int fd, long long off, int wh); long vfs_size(int fd); int vfs_close(int fd); FILE *vfs_fdopen(int fd, const char *mode);
#include <sys/stat.h>
#define REAL(name, ty) static __typeof__(ty) real_; if (!real_) real_ = (ty)dlsym(RTLD_NEXT, name)
#define VLOCK(e) ({ pthread_mutex_lock(&mu); __typeof__(e) r_ = (e); pthread_mutex_unlock(&mu); r_; })
ssize_t read(int fd, void *b, size_t n) { if (vfs_isfd(fd)) return VLOCK(vfs_rw(fd, b, n, 0)); REAL("read", ssize_t (*)(int, void *, size_t)); return real_(fd, b, n); }
ssize_t write(int fd, const void *b, size_t n) { if (vfs_isfd(fd)) return VLOCK(vfs_rw(fd, (void *)b, n, 1)); REAL("write", ssize_t (*)(int, const void *, size_t)); return real_(fd, b, n); }
int close(int fd) { if (vfs_isfd(fd)) return VLOCK(vfs_close(fd)); REAL("close", int (*)(int)); return real_(fd); }
long long lseek64(int fd, long long o, int wh) { if (vfs_isfd(fd)) return VLOCK(vfs_seek(fd, o, wh)); REAL("lseek64", long long (*)(int, long long, int)); return real_(fd, o, wh); }
FILE *fdopen(int fd, const char *m) { if (vfs_isfd(fd)) return VLOCK(vfs_fdopen(fd, m)); REAL("fdopen", FILE *(*)(int, const char *)); return real_(fd, m); }
int __fxstat64(int ver, int fd, struct stat64 *st) { if (vfs_isfd(fd)) { memset(st, 0, sizeof *st); st->st_mode = S_IFREG | 0644; st->st_size = VLOCK(vfs_size(fd)); return 0; }
  REAL("__fxstat64", int (*)(int, int, struct stat64 *)); return real_(ver, fd, st); }

/* Flash probes for the Chrome sandbox with system("echo NOT SANDBOXED") and refuses the document load when the shell runs (the WASM libc has no shell) */
int system(const char *cmd) { if (logon) fprintf(stderr, "system(%s) refused\n", cmd ? cmd : "(null)"); return cmd ? -1 : 0; }

/* FP32's end-of-life switch declines every movie after 2021-01-12 ("EnableWhitelist blocks", NOTES "FP32 EOL time bomb"); the WASM hosts report a wall clock
   that starts at 2020-12-01. Same here: the plugin's wall-clock reads are shifted by clk_off seconds, and pthread_cond_timedwait deadlines (built from those
   reads) are shifted back, so its timers keep real durations. FAKE_DATE=0 turns this off. */
#include <sys/time.h>
static long long clk_off;
time_t time(time_t *t) { struct timespec ts; REAL("clock_gettime", int (*)(clockid_t, struct timespec *)); real_(CLOCK_REALTIME, &ts); time_t r = ts.tv_sec + clk_off; if (t) *t = r; return r; }
int gettimeofday(struct timeval *tv, void *tz) { struct timespec ts; REAL("clock_gettime", int (*)(clockid_t, struct timespec *)); real_(CLOCK_REALTIME, &ts); if (tv) { tv->tv_sec = ts.tv_sec + clk_off; tv->tv_usec = ts.tv_nsec / 1000; } return 0; }
int clock_gettime(clockid_t c, struct timespec *ts) { REAL("clock_gettime", int (*)(clockid_t, struct timespec *)); int r = real_(c, ts); if (!r && c == CLOCK_REALTIME) ts->tv_sec += clk_off; return r; }
int pthread_cond_timedwait(pthread_cond_t *cv, pthread_mutex_t *m, const struct timespec *at) {
  static int (*real_)(pthread_cond_t *, pthread_mutex_t *, const struct timespec *); if (!real_) real_ = dlvsym(RTLD_NEXT, "pthread_cond_timedwait", "GLIBC_2.3.2");
  struct timespec t = *at; t.tv_sec -= clk_off; return real_(cv, m, &t); }

/* ppb_shim.c serves System/mms.cfg and System/mm.cfg from /etc/adobe; here they come from $MMS_CFG and $MM_CFG instead (unset: no file, Flash's defaults) */
#include <fcntl.h>
#include <stdarg.h>
int open(const char *p, int fl, ...) { va_list ap; va_start(ap, fl); int mode = va_arg(ap, int); va_end(ap);
  if (!strcmp(p, "/etc/adobe/mms.cfg") || !strcmp(p, "/etc/adobe/mm.cfg")) { p = getenv(p[12] == 's' ? "MMS_CFG" : "MM_CFG"); if (!p) return -1; }
  REAL("open", int (*)(const char *, int, ...)); return real_(p, fl, mode); }

static void write_ppm(const char *fn, const unsigned *fb, int w, int h) { FILE *f = fopen(fn, "wb"); if (!f) return; fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { unsigned c = fb[y * 1024 + x]; fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); } fclose(f); }

/* PROF=file: SIGPROF sampler (1 kHz CPU time, all threads) over the stats window; writes one sample per line: the rebased address (native - plugin base + 0x8000000,
   the f_XXXXXXXX space of the lifted code) for plugin code, else "x <symbol>" (libc, host). Session 57 per-function native vs WASM comparison. */
#include <signal.h>
#include <ucontext.h>
static u32 *prof_s; static volatile int prof_n; static u32 plug_lo, plug_hi;
static void on_prof(int sig, siginfo_t *si, void *uc) { int i = __sync_fetch_and_add(&prof_n, 1); if (i < (1 << 21)) prof_s[i] = ((ucontext_t *)uc)->uc_mcontext.gregs[REG_EIP]; }
static void prof_start(void) { prof_s = malloc(4 << 21); struct sigaction sa = {0}; sa.sa_sigaction = on_prof; sa.sa_flags = SA_SIGINFO | SA_RESTART; sigaction(SIGPROF, &sa, 0);
  struct itimerval it = { { 0, 1000 }, { 0, 1000 } }; setitimer(ITIMER_PROF, &it, 0); }
static void prof_stop(const char *fn) { struct itimerval it = {0}; setitimer(ITIMER_PROF, &it, 0); FILE *f = fopen(fn, "w"); int n = prof_n < (1 << 21) ? prof_n : (1 << 21);
  for (int i = 0; i < n; i++) { u32 a = prof_s[i]; if (a >= plug_lo && a < plug_hi) fprintf(f, "%x\n", a - plug_lo + 0x8000000u);
    else { Dl_info di = {0}; if (!dladdr((void *)(unsigned long)a, &di)) fprintf(f, "x anon\n"); else if (di.dli_sname) fprintf(f, "x %s\n", di.dli_sname); else fprintf(f, "x %s\n", di.dli_fname ? di.dli_fname : "?"); } }   /* anon: JIT code or other anonymous mappings */
  fclose(f); fprintf(stderr, "prof: %d samples -> %s\n", n, fn); }

static long rss_kb(const char *k) { FILE *f = fopen("/proc/self/status", "r"); char l[256]; long v = -1; size_t n = strlen(k);
  while (f && fgets(l, sizeof l, f)) if (!strncmp(l, k, n) && l[n] == ':') { v = atol(l + n + 1); break; } if (f) fclose(f); return v; }
static double cpu_ms(void) { struct rusage u; getrusage(RUSAGE_SELF, &u); return u.ru_utime.tv_sec * 1000.0 + u.ru_utime.tv_usec / 1000.0 + u.ru_stime.tv_sec * 1000.0 + u.ru_stime.tv_usec / 1000.0; }
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: pphost <swf> [seconds] [width] [height]\n"); return 1; }
  const char *swf = argv[1]; double secs = argc > 2 ? atof(argv[2]) : 10; int W = argc > 3 ? atoi(argv[3]) : 320, H = argc > 4 ? atoi(argv[4]) : 240;
  double warm = getenv("WARM") ? atof(getenv("WARM")) : 2; logon = getenv("LOG") != 0; cblog = getenv("CBLOG") ? atoi(getenv("CBLOG")) : 0; shot = getenv("SHOT"); int memlog = getenv("MEMLOG") ? atoi(getenv("MEMLOG")) : 0;
  const char *so = getenv("PPSO") ? getenv("PPSO") : "/home/user/work/pp403/libpepflashplayer.so";
  if (!getenv("FAKE_DATE") || atoi(getenv("FAKE_DATE"))) { struct timespec ts; REAL("clock_gettime", int (*)(clockid_t, struct timespec *)); real_(CLOCK_REALTIME, &ts); clk_off = 1606780800LL - ts.tv_sec; }   /* 2020-12-01 UTC */
  main_thr = pthread_self(); make_stubs(); sstack = aligned_alloc(16, 1 << 20); nat_esp = (u32)(unsigned long)sstack + (1 << 20) - 64;   /* the main thread pumps the shim from its own scratch stack */
  char abs[1024]; if (!realpath(swf, abs)) { perror(swf); return 1; }
  void *h = dlopen(so, RTLD_NOW); if (!h) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }
  u32 initm = (u32)(unsigned long)dlsym(h, "PPP_InitializeModule"), getif = (u32)(unsigned long)dlsym(h, "PPP_GetInterface");
  { Dl_info di; if (dladdr((void *)(unsigned long)initm, &di)) { plug_lo = (u32)(unsigned long)di.dli_fbase; plug_hi = plug_lo + 0x1000000; if (logon) fprintf(stderr, "plugin base %p\n", di.dli_fbase); } }
  long rss0 = rss_kb("VmRSS");
  pthread_mutex_lock(&mu); rt_ppb_set_no3d(1); rt_ppb_set_size(W, H, 1000); if (getenv("TRACE")) rt_ppb_trace(1); u32 view = rt_ppb_view(); pthread_mutex_unlock(&mu);
  t_start = now_ms(); int prof_early = getenv("PROF") && warm == 0; if (prof_early) prof_start();   /* WARM=0: profile from InitializeModule (jitbench runs its script inside HandleDocumentLoad) */
  u32 r = pcall(initm, 2, 0x1234u, rt_ppb_get_fn()); if (r) { fprintf(stderr, "PPP_InitializeModule -> %d\n", (int)r); return 1; }
  u32 ppp = pcall(getif, 1, (u32)(unsigned long)"PPP_Instance;1.1"); if (!ppp) { fprintf(stderr, "no PPP_Instance\n"); return 1; }
  char ws[16], hs[16]; snprintf(ws, sizeof ws, "%d", W); snprintf(hs, sizeof hs, "%d", H); const char *bn = strrchr(abs, '/'); bn = bn ? bn + 1 : abs;
  char src[1100]; snprintf(src, sizeof src, "/%s", bn);
  const char *an[] = { "id", "name", "src", "width", "height", "wmode" }, *av[] = { "flash", "flash", src, ws, hs, getenv("WMODE") ? getenv("WMODE") : "direct" };
  pthread_mutex_lock(&mu); u32 ld = rt_ppb_doc_loader(abs); pthread_mutex_unlock(&mu);
  if (!ld) { fprintf(stderr, "cannot read %s\n", abs); return 1; }
  u32 *P = (u32 *)(unsigned long)ppp;
  u32 rc = pcall(P[0], 4, 1u, 6u, (u32)(unsigned long)an, (u32)(unsigned long)av);
  pcall(P[2], 2, 1u, view); pcall(P[3], 2, 1u, 1u);
  u32 rl = pcall(P[4], 2, 1u, ld); if (logon) fprintf(stderr, "DidCreate -> %u, HandleDocumentLoad -> %u\n", rc & 255, rl & 255);
  /* SEQ (as web/pptest.js): h:x,y move; p:x,y move, press, hold PRESSMS (200), release; w:ms wait; s:file.ppm last frame. Frame stats start WARM s after the last step. */
  u32 ppi = pcall(getif, 1, (u32)(unsigned long)"PPP_InputEvent;0.1"); const char *seq = getenv("SEQ"); int pressms = getenv("PRESSMS") ? atoi(getenv("PRESSMS")) : 200;
  char seqbuf[2048]; snprintf(seqbuf, sizeof seqbuf, "%s", seq ? seq : ""); char *sp = seqbuf; double seq_t = now_ms() + (getenv("SEQDELAY") ? atof(getenv("SEQDELAY")) : 3000), seq_end = 0; int pend_up = 0, ux = 0, uy = 0; keepfb = seq != 0;
#define INPUT(ty, md, x, y, cl) do { pthread_mutex_lock(&mu); u32 ev_ = rt_ppb_input_new(ty, md, 0, x, y, cl, 0, 0); pthread_mutex_unlock(&mu); if (ppi) pcall(LD32(ppi), 2, 1u, ev_); } while (0)
  if (!seq || !*seq) seq_end = t_start;
  double t_created = now_ms() - t_start, tw = 0, cw = 0, tend = t_start + secs * 1000, nextmem = memlog ? now_ms() + memlog : 1e300; int fw = 0;
  while (now_ms() < tend) {
    pthread_mutex_lock(&mu); int n = rt_ppb_pump(); pthread_mutex_unlock(&mu);
    double t = now_ms();
    while (!seq_end && t >= seq_t) {
      if (pend_up) { INPUT(1, 0, ux, uy, 1); pend_up = 0; seq_t = t + 50; continue; }
      while (*sp == ';' || *sp == ' ') sp++;
      if (!*sp) { seq_end = t; break; }
      char k = sp[0]; int x = 0, y = 0; char *e = strchr(sp, ';'); if (e) *e = 0;
      if (k == 'h' || k == 'p' || k == 'c') { sscanf(sp + 2, "%d,%d", &x, &y); INPUT(2, 0, x, y, 0); seq_t = t + 50;
        if (k != 'h') { usleep(50000); INPUT(0, 64, x, y, 1); pend_up = 1; ux = x; uy = y; seq_t = now_ms() + pressms; } }
      else if (k == 'w') seq_t = t + atof(sp + 2);
      else if (k == 's') { pthread_mutex_lock(&mu); write_ppm(sp + 2, last_fb, last_w, last_h); pthread_mutex_unlock(&mu); }
      if (logon) fprintf(stderr, "SEQ %s at %.0f ms\n", sp, t - t_start);
      sp = e ? e + 1 : sp + strlen(sp);
    }
    if (!tw && seq_end && t - seq_end >= warm * 1000 && t - t_start >= warm * 1000) { tw = t; cw = cpu_ms(); fw = nft; if (getenv("PROF") && !prof_early) prof_start(); }
    if (t >= nextmem) { fprintf(stderr, "mem: t=%.1f rss=%ld MB frames=%d\n", (t - t_start) / 1000, rss_kb("VmRSS") / 1024, nft); nextmem = t + memlog; }
    if (!n) usleep(500);
  }
  double t1 = now_ms(), c1 = cpu_ms(); if (getenv("PROF") && (tw || prof_early)) prof_stop(getenv("PROF"));
  int k = 0; double *d = malloc((nft + 1) * sizeof *d), sum = 0, sq = 0;
  for (int i = fw + 1; i < nft; i++) { double x = ft[i] - ft[i - 1]; d[k++] = x; sum += x; sq += x * x; }
  qsort(d, k, sizeof *d, cmpd); double mean = k ? sum / k : 0, sd = k ? __builtin_sqrt(sq / k - mean * mean) : 0;
  printf("native: {\"swf\":\"%s\",\"created_ms\":%.0f,\"frames\":%d,\"fps\":%.1f,\"meanMs\":%.1f,\"sdMs\":%.1f,\"p50\":%.1f,\"p95\":%.1f,\"max\":%.1f,"
         "\"cpuPct\":%.0f,\"untilGreenMs\":%.0f,\"rssMB\":%ld,\"peakMB\":%ld,\"rssBaseMB\":%ld,\"audioFrames\":%ld}\n",
    bn, t_created, nft, tw ? (nft - fw) * 1000.0 / (t1 - tw) : 0, mean, sd, k ? d[k / 2] : 0, k ? d[(int)(k * 0.95)] : 0, k ? d[k - 1] : 0,
    tw ? (c1 - cw) * 100 / (t1 - tw) : 0, t_green, rss_kb("VmRSS") / 1024, rss_kb("VmHWM") / 1024, rss0 / 1024, audio_frames);
  if (shot && last_w) write_ppm(shot, last_fb, last_w, last_h);
  if (getenv("SCANJIT")) {   /* debug: look for a 4-byte little-endian constant in executable anonymous mappings (JIT code) */
    u32 want = (u32)strtoul(getenv("SCANJIT"), 0, 16); FILE *mf = fopen("/proc/self/maps", "r"); char l[512]; int nx = 0, hit = 0;
    while (mf && fgets(l, sizeof l, mf)) { unsigned long lo, hi; char perm[8]; int n = 0; if (sscanf(l, "%lx-%lx %7s %*s %*s %*s%n", &lo, &hi, perm, &n) < 3) continue;
      if (perm[2] != 'x' || strchr(l, '/') || strstr(l, "[")) continue; nx++;
      for (unsigned long a = lo; a + 4 <= hi; a++) if (*(u32 *)a == want) { fprintf(stderr, "SCANJIT hit %lx in %lx-%lx\n", a, lo, hi); hit++; } }
    fprintf(stderr, "SCANJIT %x: %d exec anon mappings, %d hits\n", want, nx, hit); if (mf) fclose(mf); }
  fflush(stdout); _exit(0);
}

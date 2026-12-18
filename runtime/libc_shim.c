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
  call_ind(fn); esp += 16;
}
void imp___libc_start_main(void) {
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
void imp_mmap(void) { u32 len = ARG(1); { char b[96]; snprintf(b, sizeof b, "mmap addr=%x len=%x prot=%x flags=%x", ARG(0), len, ARG(2), ARG(3)); host_log(b); } if ((ARG(3) & 0x10) && ARG(0)) { if (ARG(3) & 0x20) memset(PTR(0), 0, len); RV(ARG(0)); } else if (ARG(3) & 0x20 /*MAP_ANON*/) { void *p = aligned_alloc(65536, (len + 65535) & ~65535u); if (p) memset(p, 0, len); RV(p ? p : (void *)-1); } else RV(-1); }
void imp_munmap(void) { RV(0); }
void imp_mprotect(void) { RV(0); }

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
  call_ind(qs_cmp); esp += 12; return (int)eax;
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
void imp_gettimeofday(void) { struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); if (ARG(0)) { ST32(ARG(0), ts.tv_sec); ST32(ARG(0) + 4, ts.tv_nsec / 1000); } RV(0); }
void imp_clock_gettime(void) { struct timespec ts; clock_gettime(ARG(0) == 0 ? CLOCK_REALTIME : CLOCK_MONOTONIC, &ts); ST32(ARG(1), ts.tv_sec); ST32(ARG(1) + 4, ts.tv_nsec); RV(0); }
void imp_usleep(void) { RV(0); }
void imp_sleep(void) { RV(0); }
void imp_nanosleep(void) { RV(0); }
void imp_sched_yield(void) { RV(0); }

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
P0(pthread_mutex_init) P0(pthread_mutex_lock) P0(pthread_mutex_unlock) P0(pthread_mutex_trylock) P0(pthread_mutex_destroy)
P0(pthread_mutexattr_init) P0(pthread_mutexattr_settype) P0(pthread_mutexattr_destroy)
P0(pthread_cond_init) P0(pthread_cond_signal) P0(pthread_cond_broadcast) P0(pthread_cond_destroy) P0(pthread_condattr_init) P0(pthread_condattr_setclock)
P0(pthread_attr_init) P0(pthread_attr_destroy) P0(pthread_attr_setdetachstate) P0(pthread_attr_setstacksize) P0(pthread_attr_setguardsize)
void imp_pthread_self(void) { RV(1); }
void imp_pthread_cond_wait(void) { RV(0); }
void imp_pthread_cond_timedwait(void) { RV(110 /*ETIMEDOUT*/); }
void imp_pthread_once(void) { u32 o = ARG(0), fn = ARG(1); if (!LD32(o)) { ST32(o, 1); esp -= 4; ST32(esp, 0); call_ind(fn); esp += 4; } RV(0); }
static u32 tsd[64]; static u32 tsd_n = 1;
void imp_pthread_key_create(void) { ST32(ARG(0), tsd_n++); RV(0); }
void imp_pthread_key_delete(void) { RV(0); }
void imp_pthread_getspecific(void) { RV(tsd[ARG(0) & 63]); }
void imp_pthread_setspecific(void) { tsd[ARG(0) & 63] = ARG(1); RV(0); }
void imp_pthread_create(void) { RV(11 /*EAGAIN*/); }
/* TODO: real setjmp/longjmp via wasm exception handling. For now setjmp returns 0, longjmp traps. */
void imp__setjmp(void) { RV(0); }
void imp_longjmp(void) { rt_trap("longjmp unsupported"); }
void imp__longjmp(void) { rt_trap("longjmp unsupported"); }

/* ---- files: wasi-libc backed; stat results converted to i386 struct stat64 ---- */
static void fill_stat64(u32 p, const struct stat *s) {
  memset((void *)(unsigned long)p, 0, 96);
  ST32(p, (u32)s->st_dev); ST32(p + 12, (u32)s->st_ino);
  u32 mode = S_ISDIR(s->st_mode) ? 040755 : 0100644; ST32(p + 16, mode); ST32(p + 20, (u32)s->st_nlink);
  ST64(p + 44, (u64)s->st_size); ST32(p + 52, 4096); ST64(p + 56, ((u64)s->st_size + 511) / 512);
  ST32(p + 64, (u32)(s->st_atim.tv_nsec ? s->st_atim.tv_sec : s->st_atim.tv_sec)); ST32(p + 72, (u32)s->st_mtim.tv_sec); ST32(p + 80, (u32)s->st_ctim.tv_sec);
  ST64(p + 88, (u64)s->st_ino);
}
static void do_stat(const char *path, u32 buf, int follow) { struct stat st; int r = stat(path, &st); if (r == 0) fill_stat64(buf, &st); RV(r); }
void imp___xstat64(void) { do_stat(STR(1), ARG(2), 1); }
void imp___xstat(void) { do_stat(STR(1), ARG(2), 1); }
void imp___lxstat64(void) { do_stat(STR(1), ARG(2), 0); }
void imp_access(void) { struct stat st; RV(stat(STR(0), &st)); }
void imp_euidaccess(void) { struct stat st; RV(stat(STR(0), &st)); }
void imp_open(void) { int fl = ARG(1), wf = 0; if ((fl & 3) == 1) wf = O_WRONLY; else if ((fl & 3) == 2) wf = O_RDWR; else wf = O_RDONLY; if (fl & 0100) wf |= O_CREAT; if (fl & 01000) wf |= O_TRUNC; if (fl & 0200) wf |= O_EXCL; RV(open(STR(0), wf, 0644)); }
void imp_close(void) { RV(close(ARG(0))); }
void imp_read(void) { RV(read(ARG(0), PTR(1), ARG(2))); }
void imp_write(void) { RV(write(ARG(0), PTR(1), ARG(2))); }
void imp_lseek(void) { RV(lseek(ARG(0), (s32)ARG(1), ARG(2))); }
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

/* rt_native.c: i386 Linux static reference build of the same AIR engine objects (no libc).
 * Supplies what the browser host supplies to the wasm build, using raw system calls. */
#include <stddef.h>
#include <stdint.h>
static int sys(int n, int a, int b, int c) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory"); return r; }
void host_write(int fd, const char *p, int n) { sys(4, fd, (int)p, n); }
void host_abort(int c) { sys(1, c, 0, 0); for (;;) {} }
struct ts { long s, ns; };
double host_now(void) { struct ts t; sys(265, 1, (int)&t, 0); return t.s * 1000.0 + t.ns / 1e6; }   /* CLOCK_MONOTONIC */
double host_date(void) { struct ts t; sys(265, 0, (int)&t, 0); return t.s * 1000.0 + t.ns / 1e6; }
/* x87 maths */
double m_sin(double x) { __asm__("fsin" : "+t"(x)); return x; }
double m_cos(double x) { __asm__("fcos" : "+t"(x)); return x; }
double m_tan(double x) { double r; __asm__("fptan\n\tfstp %%st(0)" : "=t"(r) : "0"(x)); return r; }
double m_atan2(double y, double x) { double r; __asm__("fpatan" : "=t"(r) : "0"(x), "u"(y) : "st(1)"); return r; }
double m_atan(double x) { return m_atan2(x, 1.0); }
double m_log(double x) { double r; __asm__("fldln2\n\tfxch\n\tfyl2x" : "=t"(r) : "0"(x)); return r; }
static double exp2_(double x) { double i = __builtin_rint(x), f = x - i, r; __asm__("f2xm1" : "=t"(r) : "0"(f)); r += 1.0; __asm__("fscale" : "=t"(r) : "0"(r), "u"(i)); return r; }
double m_exp(double x) { return exp2_(x * 1.4426950408889634); }
double m_pow(double x, double y) { if (y == 0) return 1; if (x == 0) return 0; if (x < 0) { double i = __builtin_trunc(y); if (i != y) return __builtin_nan(""); double r = exp2_(y * (m_log(-x) * 1.4426950408889634)); return ((long long)i & 1) ? -r : r; } return exp2_(y * m_log(x) * 1.4426950408889634); }
double m_asin(double x) { return m_atan2(x, __builtin_sqrt(1 - x * x)); }
double m_acos(double x) { return m_atan2(__builtin_sqrt(1 - x * x), x); }
double m_fmod(double x, double y) { double r; __asm__("1: fprem\n\tfnstsw %%ax\n\tsahf\n\tjp 1b" : "=t"(r) : "0"(x), "u"(y) : "ax", "cc"); return r; }
/* memory: one big lazily committed arena in .bss */
static unsigned char arena[1536u << 20] __attribute__((aligned(4096)));
static size_t arena_used;
void *native_sbrk(size_t n) { if (arena_used + n > sizeof arena) return 0; void *p = arena + arena_used; arena_used += n; return p; }
/* stack bounds, as wasm-ld provides them for the wasm build */
static uintptr_t stack_top;
uintptr_t rt_stack_high(void) { return stack_top; }
uintptr_t rt_stack_low(void) { return stack_top - (7u << 20); }   /* default 8 MB stack */
/* entry: _start passes the initial stack pointer; runs each ABC file named on the command line */
int air_init(void); int air_run(const uint8_t *abc, int len); void *air_alloc(int n);
static void puts_(const char *s) { int n = 0; while (s[n]) n++; host_write(1, s, n); }
static void putn(double v) { char b[32]; int i = 30; long long x = (long long)(v * 10 + 0.5); b[31] = 0; b[i--] = '0' + x % 10; x /= 10; b[i--] = '.'; do { b[i--] = '0' + x % 10; x /= 10; } while (x); puts_(b + i + 1); }
extern void (*__init_array_start[])(void) __attribute__((weak)); extern void (*__init_array_end[])(void) __attribute__((weak));
void native_main(int *sp) {
    stack_top = (uintptr_t)sp;
    for (void (**f)(void) = __init_array_start; f < __init_array_end; f++) (*f)();   /* static constructors */
    int argc = sp[0]; char **argv = (char**)(sp + 1);
    extern int air_gc_mode;
    for (char **e = argv + argc + 1; *e; e++)   /* AIR_GC_MODE=<n>: GC mode for testing (see host.cpp) */
        { const char *k = *e, *p = "AIR_GC_MODE="; while (*p && *k == *p) k++, p++; if (!*p) air_gc_mode = *k - 48; }
    double t = host_now(); int ok = air_init(); puts_(ok ? "init ok " : "init FAILED "); putn(host_now() - t); puts_(" ms\n");
    if (!ok) host_abort(1);
    for (int i = 1; i < argc; i++) {
        int fd = sys(5, (int)argv[i], 0, 0); if (fd < 0) { puts_("cannot open\n"); continue; }
        unsigned char *buf = air_alloc(64 << 20); int n = 0, r;
        while ((r = sys(3, fd, (int)(buf + n), (64 << 20) - n)) > 0) n += r;
        sys(6, fd, 0, 0);
        puts_(argv[i]); puts_(": "); t = host_now(); air_run(buf, n); puts_("  "); putn(host_now() - t); puts_(" ms\n");
    }
    host_abort(0);
}
__asm__(".globl _start\n_start:\n movl %esp,%eax\n andl $-16,%esp\n subl $12,%esp\n pushl %eax\n call native_main\n hlt\n");
/* setjmp/longjmp for the AVM's TRY/CATCH (jmp_buf is 28 ints: ebx esi edi ebp esp eip) */
__asm__(".globl setjmp\nsetjmp:\n movl 4(%esp),%eax\n movl %ebx,0(%eax)\n movl %esi,4(%eax)\n movl %edi,8(%eax)\n movl %ebp,12(%eax)\n"
        " leal 4(%esp),%ecx\n movl %ecx,16(%eax)\n movl (%esp),%ecx\n movl %ecx,20(%eax)\n xorl %eax,%eax\n ret\n"
        ".globl longjmp\nlongjmp:\n movl 4(%esp),%edx\n movl 8(%esp),%eax\n testl %eax,%eax\n jnz 1f\n incl %eax\n1:\n"
        " movl 0(%edx),%ebx\n movl 4(%edx),%esi\n movl 8(%edx),%edi\n movl 12(%edx),%ebp\n movl 16(%edx),%esp\n jmp *20(%edx)\n");
/* 64-bit division helpers (no libgcc for i386 here) */
static uint64_t udivmod64(uint64_t n, uint64_t d, uint64_t *rem) {
    if (d == 0) host_abort(8);
    if ((n >> 32) == 0 && (d >> 32) == 0) { if (rem) *rem = (uint32_t)n % (uint32_t)d; return (uint32_t)n / (uint32_t)d; }
    uint64_t q = 0, r = 0;
    for (int i = 63; i >= 0; i--) { r = (r << 1) | ((n >> i) & 1); if (r >= d) { r -= d; q |= 1ull << i; } }
    if (rem) *rem = r; return q;
}
uint64_t __udivdi3(uint64_t n, uint64_t d) { return udivmod64(n, d, 0); }
uint64_t __umoddi3(uint64_t n, uint64_t d) { uint64_t r; udivmod64(n, d, &r); return r; }
int64_t __divdi3(int64_t n, int64_t d) { int neg = (n < 0) ^ (d < 0); uint64_t q = udivmod64(n < 0 ? -(uint64_t)n : (uint64_t)n, d < 0 ? -(uint64_t)d : (uint64_t)d, 0); return neg ? -(int64_t)q : (int64_t)q; }
int64_t __moddi3(int64_t n, int64_t d) { uint64_t r; udivmod64(n < 0 ? -(uint64_t)n : (uint64_t)n, d < 0 ? -(uint64_t)d : (uint64_t)d, &r); return n < 0 ? -(int64_t)r : (int64_t)r; }
double floor(double x) { return __builtin_floor(x); }   /* roundsd with -msse4.1 */
double ceil(double x) { return __builtin_ceil(x); }

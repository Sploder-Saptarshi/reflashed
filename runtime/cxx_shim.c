/* libstdc++ / misc glibc import shims (cdecl, emulated stack) */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <ctype.h>
#include "rt.h"
#define ARG(n) LD32(esp + 4 + 4 * (n))
#define PTR(n) ((void *)(unsigned long)ARG(n))
#define STR(n) ((const char *)(unsigned long)ARG(n))
#define RV(v) do { eax = (u32)(unsigned long)(v); } while (0)
static inline double DARG(int s) { double d; __builtin_memcpy(&d, (void *)(unsigned long)(esp + 4 + 4 * s), 8); return d; }
static inline float FARG(int s) { float f; __builtin_memcpy(&f, (void *)(unsigned long)(esp + 4 + 4 * s), 4); return f; }
#define FRET(v) FPUSH((double)(v))
#define M1(n) void imp_##n(void) { FRET(n(DARG(0))); }
#define M1F(n) void imp_##n(void) { FRET(n(FARG(0))); }
M1(ceil) M1(floor) M1(log10) M1F(floorf)
/* Session 36: rintf = f32.nearest (ties-to-even, same as x86 default MXCSR); out of range/NaN gives the x86 "integer indefinite" 0x80000000 */
void imp_lrintf(void) { float r = __builtin_rintf(FARG(0)); eax = (r >= -2147483648.0f && r < 2147483648.0f) ? (u32)(int)r : 0x80000000u; }

/* operator new/delete */
void imp__Znwj(void) { RV(malloc(ARG(0) ? ARG(0) : 1)); }
void imp__Znaj(void) { RV(malloc(ARG(0) ? ARG(0) : 1)); }
void imp__ZnwjRKSt9nothrow_t(void) { RV(malloc(ARG(0) ? ARG(0) : 1)); }
void imp__ZnajRKSt9nothrow_t(void) { RV(malloc(ARG(0) ? ARG(0) : 1)); }
void imp__ZdlPv(void) { free(PTR(0)); }
void imp__ZdaPv(void) { free(PTR(0)); }
void imp__ZSt17__throw_bad_allocv(void) { rt_unimpl("bad_alloc", 0); }
void imp___cxa_pure_virtual(void) { rt_unimpl("pure_virtual", 0); }
void imp___stack_chk_fail(void) { rt_unimpl("stack_chk_fail", 0); }
void imp___cxa_guard_acquire(void) { RV(LD8(ARG(0)) ? 0 : 1); }
void imp___cxa_guard_release(void) { ST8(ARG(0), 1); }
void imp__ZNSt8ios_base4InitC1Ev(void) {}
void imp__ZNSt8ios_base4InitD1Ev(void) {}

/* old-ABI (COW) std::string: object is one pointer to chars; rep header {len,cap,refc} precedes chars */
static u32 str_new(const char *s, u32 n) {
  u8 *r = malloc(12 + n + 1); ((u32 *)r)[0] = n; ((u32 *)r)[1] = n; ((u32 *)r)[2] = 0;
  memcpy(r + 12, s, n); r[12 + n] = 0; return (u32)(unsigned long)(r + 12);
}
void imp__ZNSsC1EPKcRKSaIcE(void) { u32 t = ARG(0); const char *s = STR(1); ST32(t, str_new(s, s ? strlen(s) : 0)); }
void imp__ZNSsC1ERKSs(void) { u32 o = LD32(ARG(1)); ST32(ARG(0), str_new((const char *)(unsigned long)o, LD32(o - 12))); }
void imp__ZNSs6assignERKSs(void) { u32 t = ARG(0), o = LD32(ARG(1)); u32 old = LD32(t);
  ST32(t, str_new((const char *)(unsigned long)o, LD32(o - 12))); (void)old; RV(t); }
void imp__ZNKSs7compareEPKc(void) { RV(strcmp((const char *)(unsigned long)LD32(ARG(0)), STR(1))); }
void imp__ZNSs4_Rep10_M_destroyERKSaIcE(void) { free(PTR(0)); }

/* ctype tables (glibc layout: index -128..255) */
static unsigned short ctab[384]; static int ltab[384], utab[384]; static const unsigned short *cptr; static const int *lptr, *uptr;
static void ctype_init(void) {
  if (cptr) return;
  for (int i = -128; i < 256; i++) { int c = i < 0 ? 0 : i; unsigned short m = 0;
    if (c < 128) { if (isupper(c)) m |= 0x100; if (islower(c)) m |= 0x200; if (isalpha(c)) m |= 0x400; if (isdigit(c)) m |= 0x800;
      if (isxdigit(c)) m |= 0x1000; if (isspace(c)) m |= 0x2000; if (isprint(c)) m |= 0x4000; if (isgraph(c)) m |= 0x8000;
      if (c == ' ' || c == '\t') m |= 0x1; if (iscntrl(c)) m |= 0x2; if (ispunct(c)) m |= 0x4; if (isalnum(c)) m |= 0x8; }
    ctab[i + 128] = m; ltab[i + 128] = (c < 128) ? tolower(c) : i; utab[i + 128] = (c < 128) ? toupper(c) : i; }
  cptr = ctab + 128; lptr = ltab + 128; uptr = utab + 128;
}
static const unsigned short *volatile cp_cell; static const int *volatile lp_cell, *volatile up_cell;
void imp___ctype_b_loc(void) { ctype_init(); cp_cell = cptr; RV(&cp_cell); }
void imp___ctype_tolower_loc(void) { ctype_init(); lp_cell = lptr; RV(&lp_cell); }
void imp___ctype_toupper_loc(void) { ctype_init(); up_cell = uptr; RV(&up_cell); }

/* 64-bit helpers: args by value on stack */
static inline long long A64(int s) { return (long long)LD64(esp + 4 + 4 * s); }
static void R64(long long v) { eax = (u32)v; edx = (u32)((unsigned long long)v >> 32); }
void imp___divdi3(void) { R64(A64(0) / A64(2)); }
void imp___moddi3(void) { R64(A64(0) % A64(2)); }
void imp___udivdi3(void) { R64((long long)((unsigned long long)A64(0) / (unsigned long long)A64(2))); }
void imp___umoddi3(void) { R64((long long)((unsigned long long)A64(0) % (unsigned long long)A64(2))); }

/* misc */
void imp_calloc(void) { RV(calloc(ARG(0), ARG(1))); }
void imp_memcmp(void) { RV(memcmp(PTR(0), PTR(1), ARG(2))); }
void imp_stpcpy(void) { RV(stpcpy(PTR(0), STR(1))); }
void imp_strcspn(void) { RV(strcspn(STR(0), STR(1))); }
void imp_strncat(void) { RV(strncat(PTR(0), STR(1), ARG(2))); }
void imp_perror(void) {}
void imp_pthread_yield(void) { RV(0); }
void imp_sigaddset(void) { RV(0); }
void imp_wordexp(void) { RV(1); }
void imp_freopen(void) { RV(0); }
void imp_inet_addr(void) { RV(-1); }
void imp___getdelim(void) { RV(-1); }
static u32 tsd_k = 100;
void imp___pthread_key_create(void) { ST32(ARG(0), tsd_k++); RV(0); }

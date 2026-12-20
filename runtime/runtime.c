#include "rt.h"
u32 eax, ecx, edx, ebx, esp, ebp, esi, edi, fs_base, gs_base, df;
u64x2 xmm[8]; u64x1 mm[8];
double fpu_st[8]; u32 fpu_top, fpu_cw = 0x37f, fpu_sw;

#define IMPORT_NOTE(s) __attribute__((import_module("env"), import_name(s)))
IMPORT_NOTE("host_trap") void host_trap(const char *what, u32 addr);

void rt_unimpl(const char *w, u32 a) { host_trap(w, a); __builtin_trap(); }
void rt_trap(const char *w) { host_trap(w, 0); __builtin_trap(); }
int rt_native_call(u32 t);
void host_log(const char *);
static char *hx(char *o, const char *tag, u32 v) { while (*tag) *o++ = *tag++; for (int i = 28; i >= 0; i -= 4) *o++ = "0123456789abcdef"[(v >> i) & 15]; *o++ = ' '; return o; }
static void miss_dump(u32 t) { char b[600], *o = b; u32 e = esp; o = hx(o, "MISS t=", t); o = hx(o, "eax=", eax); o = hx(o, "ecx=", ecx); o = hx(o, "edx=", edx); o = hx(o, "esi=", esi); o = hx(o, "edi=", edi); o = hx(o, "ebp=", ebp); o = hx(o, "esp=", e);
  for (int i = 0; i < 6; i++) o = hx(o, "s=", LD32(e + 4 * i)); o = hx(o, "[eax]=", LD32(eax)); o = hx(o, "[eax+4]=", LD32(eax + 4)); o = hx(o, "[eax+8]=", LD32(eax + 8)); o = hx(o, "[edx]=", LD32(edx)); o = hx(o, "[edx+8]=", LD32(edx + 8)); o = hx(o, "code=", LD32(t)); o = hx(o, "", LD32(t + 4)); o = hx(o, "", LD32(t + 8)); o = hx(o, "", LD32(t + 12)); *o = 0; host_log(b); }
/* NanoJIT survey instrumentation (Session 20): inert unless the miss lands in an anonymous mapping that was mmap'd/mprotect'd PROT_EXEC.
   Dumps the buffer as "JD <base> <off> <hex>" log lines and emulates `xor eax,eax; ret` so the run continues (more buffers/methods). */
static struct { u32 base, len; } jd_reg[4096]; static int jd_n, jd_dumps;
/* Session 21 JIT bridge: host_jit(t) (JS, JSPI-suspending) translates the NanoJIT function at t into a wasm function in the shared table and returns its table index (0 = unsupported).
   jc_* is a direct-mapped cache of those indexes; jit_call() is what translated code calls (cache probe, else call_ind). */
IMPORT_NOTE("host_jit_prot") u32 host_jit_prot(u32 base, u32 len, u32 prot);
u32 rt_host_jit(u32 t);
static u32 jc_k[1024], jc_f[1024], jit_dead[1024];
#define JH(t) ((((t) >> 2) ^ ((t) >> 12)) & 1023u)
/* Session 25: translated functions are also installed in dispatch.c's ci cache (weak: older generated dispatch.c lacks these), so lifted->JIT calls (AVM2 invoking compiled methods) skip ci_slow + jd_in + the JSPI import */
__attribute__((weak)) void ci_install(u32 t, void (*f)(void)); __attribute__((weak)) void ci_remove(u32 t);
static u32 ji_list[65536]; static u32 ji_n;
static void ji_install(u32 t, u32 idx) { if (ci_install && ji_n < 65536) { ji_list[ji_n++] = t; ci_install(t, (void (*)(void))(unsigned long)idx); } }
static u32 jit_sites[]; static void jc_flush(void) { for (int i = 0; i < 1024; i++) { jc_k[i] = 0; jc_f[i] = 0; jit_dead[i] = 0; } __builtin_memset(jit_sites, 0, sizeof(u32) * 2 * 65536); if (ci_remove) { for (u32 i = 0; i < ji_n; i++) ci_remove(ji_list[i]); } ji_n = 0; }
/* Session 57: per-call-site inline caches of translated code (web/jit.js callT): {last target, table index or 0} per site. jit_lookup fills a site; jc_flush zeroes them all. */
#define JIT_NSITES 65536
static u32 jit_sites[2 * JIT_NSITES];
u32 rt_jit_sites(void) { return (u32)(unsigned long)jit_sites; }
u32 rt_jit_nsites(void) { return JIT_NSITES; }
__attribute__((weak)) u32 ci_lookup(u32 t);
u32 jit_lookup(u32 t) { u32 h = JH(t); if (jc_k[h] == t && jc_f[h]) return jc_f[h]; return ci_lookup ? ci_lookup(t) : 0; }
void jit_call(u32 t) { u32 h = JH(t); if (jc_k[h] == t && jc_f[h]) { ((void (*)(void))(unsigned long)jc_f[h])(); return; } call_ind(t); }
void jd_note(u32 base, u32 len, u32 prot) { if (host_jit_prot(base, len, prot)) jc_flush(); if (!(prot & 4)) return; for (int i = 0; i < jd_n; i++) if (jd_reg[i].base <= base && base < jd_reg[i].base + jd_reg[i].len) return; if (jd_n < 4096) { jd_reg[jd_n].base = base; jd_reg[jd_n].len = len; jd_n++; } }
void jd_note_unused(u32 base, u32 len) { if (jd_n < 4096) { for (int i = 0; i < jd_n; i++) if (jd_reg[i].base == base) { jd_reg[i].len = len; return; } } }
static int jd_try(u32 t) {
  for (int i = 0; i < jd_n; i++) if (t >= jd_reg[i].base && t < jd_reg[i].base + jd_reg[i].len) {
    if (jd_dumps >= 40) return 0; jd_dumps++;
    u32 b = jd_reg[i].base, n = jd_reg[i].len; while (n && LD8(b + n - 1) == 0) n--;
    char l[400], *o = l; o = hx(o, "JDHDR base=", b); o = hx(o, "len=", n); o = hx(o, "miss=", t); o = hx(o, "ret=", LD32(esp)); o = hx(o, "eax=", eax); o = hx(o, "ecx=", ecx); o = hx(o, "edx=", edx); *o = 0; host_log(l);
    for (u32 off = 0; off < n; off += 96) { char h[330]; char *q = h; q = hx(q, "JD ", b); q = hx(q, "", off); for (u32 k = off; k < off + 96 && k < n; k++) { u8 v = LD8(b + k); *q++ = "0123456789abcdef"[v >> 4]; *q++ = "0123456789abcdef"[v & 15]; } *q = 0; host_log(h); }
    eax = 0; esp += 4; return 1;
  }
  return 0;
}
static int jd_in(u32 t) { for (int i = 0; i < jd_n; i++) if (t >= jd_reg[i].base && t < jd_reg[i].base + jd_reg[i].len) return 1; return 0; }
void call_ind_miss_r(u32 t) { if (jd_n) { u32 h = JH(t); if (jc_k[h] == t && jc_f[h]) { ((void (*)(void))(unsigned long)jc_f[h])(); return; } } if (jd_n && jd_in(t)) { u32 h = JH(t); if (jit_dead[h] != t) { u32 idx = rt_host_jit(t); if (idx) { jc_k[h] = t; jc_f[h] = idx; ji_install(t, idx); ((void (*)(void))(unsigned long)idx)(); return; } jit_dead[h] = t; } }
  if (jd_n && jd_try(t)) return; if (t >= 0xf0000000u && rt_native_call(t)) return; if (t < 0x8000000u && t > 0x1000u && (t & 0xf0000000u) == 0) miss_dump(t); host_trap("call_ind_miss", t); __builtin_trap(); }
void call_ind_miss(u32 t) { if (t >= 0xf0000000u && rt_native_call(t)) return; host_trap("call_ind_miss", t); __builtin_trap(); }

u64x2 psadbw16(u8x16 a, u8x16 b) {
  u64 lo = 0, hi = 0;
  for (int i = 0; i < 8; i++) { lo += a[i] > b[i] ? a[i] - b[i] : b[i] - a[i]; hi += a[i+8] > b[i+8] ? a[i+8] - b[i+8] : b[i+8] - a[i+8]; }
  return (u64x2){lo, hi};
}
u64x1 psadbw8(u8x8 a, u8x8 b) {
  u64 s = 0; for (int i = 0; i < 8; i++) s += a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
  return (u64x1){s};
}
u8x16 pshufb16(u8x16 a, u8x16 m) { u8x16 r; for (int i = 0; i < 16; i++) r[i] = (m[i] & 0x80) ? 0 : a[m[i] & 15]; return r; }
u8x8 pshufb8(u8x8 a, u8x8 m) { u8x8 r; for (int i = 0; i < 8; i++) r[i] = (m[i] & 0x80) ? 0 : a[m[i] & 7]; return r; }

double fpu_rint(double v) {
  switch ((fpu_cw >> 10) & 3) {
    case 0: return __builtin_rint(v);
    case 1: return __builtin_floor(v);
    case 2: return __builtin_ceil(v);
    default: return __builtin_trunc(v);
  }
}
static u64 fist(double v, int bits, double r) {
  double lim = __builtin_ldexp(1.0, bits - 1);
  if (!(r >= -lim && r < lim)) return 1ull << (bits - 1);
  return (u64)(long long)r;
}
u64 fist_round(double v, int bits) { return fist(v, bits, fpu_rint(v)); }
u64 fist_trunc(double v, int bits) { return fist(v, bits, __builtin_trunc(v)); }

double ld_m80(u32 a) {
  u64 m = LD64(a); u16 se = LD16(a + 8);
  int e = se & 0x7fff; int s = se >> 15;
  double r;
  if (e == 0 && m == 0) r = 0.0;
  else if (e == 0x7fff) r = (m << 1) ? __builtin_nan("") : __builtin_inf();
  else r = __builtin_ldexp((double)m, e - 16383 - 63);
  return s ? -r : r;
}
void st_m80(u32 a, double v) {
  u64 m = 0; u16 se = 0;
  if (v < 0 || (v == 0 && 1 / v < 0)) { se = 0x8000; v = -v; }
  if (v != v) { se |= 0x7fff; m = 0xc000000000000000ull; }
  else if (v == __builtin_inf()) { se |= 0x7fff; m = 0x8000000000000000ull; }
  else if (v != 0) {
    int e; double f = __builtin_frexp(v, &e);      /* v = f * 2^e, f in [0.5,1) */
    m = (u64)__builtin_ldexp(f, 64); se |= (u16)(e - 1 + 16383);
  }
  ST64(a, m); ST16(a + 8, se);
}

__attribute__((import_module("env"), import_name("host_log"))) void host_log(const char *s);
u32 rt_ring[65536]; u32 rt_ring_n;
void rt_trace(u32 f) { rt_ring[rt_ring_n++ & 65535] = f; }

/* function-entry coverage (tools/cov.py): first-hit order list */
static unsigned char rt_covmap[(0x9000000 - 0x8000000) / 8]; u32 rt_covl[200000]; u32 rt_covn;
void rt_cov(u32 f) { u32 o = f - 0x8000000u; if (o >= 0x1000000u) return; if (rt_covmap[o >> 3] & (1u << (o & 7))) return; rt_covmap[o >> 3] |= 1u << (o & 7); if (rt_covn < 200000) rt_covl[rt_covn++] = f; }
void rt_cov_reset(void) { rt_covn = 0; for (unsigned i = 0; i < sizeof rt_covmap; i++) rt_covmap[i] = 0; }
u32 rt_cov_count(void) { return rt_covn; }
u32 rt_cov_at(u32 i) { return rt_covl[i]; }

void rt_dbg(unsigned a, unsigned b, unsigned c) {
  char s[40]; int n = 0; s[n++] = 'd'; s[n++] = 'b'; s[n++] = 'g';
  unsigned v[3] = { a, b, c };
  for (int k = 0; k < 3; k++) { s[n++] = ' '; for (int i = 28; i >= 0; i -= 4) s[n++] = "0123456789abcdef"[(v[k] >> i) & 15]; }
  s[n] = 0; host_log(s);
}

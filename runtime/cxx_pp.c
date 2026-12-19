/* Extra libstdc++/glibc import shims needed by libpepflashplayer.so (PPAPI): copying (non-COW) std::string, rb-tree helpers, _chk variants, misc. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <ctype.h>
#include <stdarg.h>
#include <unistd.h>
#include "rt.h"
#define ARG(n) LD32(esp + 4 + 4 * (n))
#define PTR(n) ((void *)(unsigned long)ARG(n))
#define STR(n) ((const char *)(unsigned long)ARG(n))
#define RV(v) do { eax = (u32)(unsigned long)(v); } while (0)
void imp_open(void); void imp_mmap(void);
#define P(a) ((char *)(unsigned long)(a))
/* string object = one pointer to chars; header {len,cap,refc} at chars-12. All strings here own their rep (refc ignored). */
static u32 mk(const char *s, u32 n, u32 cap) { if (cap < n) cap = n; u8 *r = malloc(12 + cap + 1); ((u32 *)r)[0] = n; ((u32 *)r)[1] = cap; ((u32 *)r)[2] = 0; if (s) memcpy(r + 12, s, n); r[12 + n] = 0; return (u32)(unsigned long)(r + 12); }
#define S(n) ((char *)(unsigned long)LD32(ARG(n)))
#define LEN(p) (*(u32 *)((p) - 12))
#define CAP(p) (*(u32 *)((p) - 8))
static int is_empty(u32 d) { return LEN(P(d)) == 0 && CAP(P(d)) == 0; }
static void setlen(u32 t, u32 n) { char *p = P(LD32(t)); LEN(p) = n; p[n] = 0; }
static void ensure(u32 t, u32 n) { char *p = P(LD32(t)); if (n <= CAP(p) && 1) { return; } u32 cap = CAP(p) * 2 > n ? CAP(p) * 2 : n; u32 nd = mk(p, LEN(p), cap); if (CAP(p) || LEN(p)) free(p - 12); ST32(t, nd); }
static void app(u32 t, const char *s, u32 n) { u32 l = LEN(P(LD32(t))); char *cp = s ? malloc(n + 1) : 0; if (cp) memcpy(cp, s, n); ensure(t, l + n); if (cp) { memcpy(P(LD32(t)) + l, cp, n); free(cp); } setlen(t, l + n); }

void imp__ZNSsD1Ev(void) { char *p = S(0); if (CAP(p) || LEN(p)) free(p - 12); }
void imp__ZNSs6appendEPKc(void) { app(ARG(0), STR(1), strlen(STR(1))); RV(ARG(0)); }
void imp__ZNSs6appendEPKcj(void) { app(ARG(0), STR(1), ARG(2)); RV(ARG(0)); }
void imp__ZNSs6appendERKSs(void) { char *o = S(1); app(ARG(0), o, LEN(o)); RV(ARG(0)); }
void imp__ZNSs6appendERKSsjj(void) { char *o = S(1); u32 pos = ARG(2), n = ARG(3), l = LEN(o); if (pos > l) rt_unimpl("string append range", 0); if (n > l - pos) n = l - pos; app(ARG(0), o + pos, n); RV(ARG(0)); }
void imp__ZNSs6assignEPKcj(void) { u32 t = ARG(0); char *cp = malloc(ARG(2) + 1); memcpy(cp, STR(1), ARG(2)); u32 nd = mk(cp, ARG(2), 0); free(cp); char *p = S(0); if (CAP(p) || LEN(p)) free(p - 12); ST32(t, nd); RV(t); }
void imp__ZNSs6assignEPKc(void) { u32 t = ARG(0); u32 n = strlen(STR(1)); char *cp = malloc(n + 1); memcpy(cp, STR(1), n); u32 nd = mk(cp, n, 0); free(cp); char *p = S(0); if (CAP(p) || LEN(p)) free(p - 12); ST32(t, nd); RV(t); }
void imp__ZNSs5clearEv(void) { setlen(ARG(0), 0); }
void imp__ZNSs9push_backEc(void) { char c = ARG(1); app(ARG(0), &c, 1); }
void imp__ZNSs6resizeEj(void) { u32 t = ARG(0), n = ARG(1), l = LEN(S(0)); if (n > l) { ensure(t, n); memset(S(0) + l, 0, n - l); } setlen(t, n); }
void imp__ZNSs7reserveEj(void) { ensure(ARG(0), ARG(1)); }
void imp__ZNSs4swapERSs(void) { u32 a = LD32(ARG(0)); ST32(ARG(0), LD32(ARG(1))); ST32(ARG(1), a); }
void imp__ZNSs12_M_leak_hardEv(void) {}
void imp__ZNSs7_M_leakEv(void) {}
void imp__ZNSs9_M_mutateEjjj(void) { u32 t = ARG(0), pos = ARG(1), n1 = ARG(2), n2 = ARG(3); char *p = S(0); u32 l = LEN(p), rest = l - pos - n1, nl = l - n1 + n2; ensure(t, nl); p = S(0); memmove(p + pos + n2, p + pos + n1, rest); LEN(p) = nl; p[nl] = 0; }
void imp__ZNSsC1EPKcjRKSaIcE(void) { ST32(ARG(0), mk(STR(1), ARG(2), 0)); }
void imp__ZNSsC1ERKSsjj(void) { char *o = S(1); u32 pos = ARG(2), n = ARG(3), l = LEN(o); if (pos > l) rt_unimpl("string ctor range", 0); if (n > l - pos) n = l - pos; ST32(ARG(0), mk(o + pos, n, 0)); }
void imp__ZNSsC1EjcRKSaIcE(void) { u32 n = ARG(1); u32 d = mk(0, 0, n); memset(P(d), (char)ARG(2), n); LEN(P(d)) = n; P(d)[n] = 0; ST32(ARG(0), d); }

void imp__ZNKSs6substrEjj(void) { char *o = S(1); u32 pos = ARG(2), n = ARG(3), l = LEN(o); if (pos > l) rt_unimpl("substr range", 0); if (n > l - pos) n = l - pos; ST32(ARG(0), mk(o + pos, n, 0)); RV(ARG(0)); }
#define NPOS 0xffffffffu
void imp__ZNKSs7compareERKSs(void) { char *a = S(0), *b = (char *)(unsigned long)LD32(ARG(1)); u32 la = LEN(a), lb = LEN(b); int r = memcmp(a, b, la < lb ? la : lb); RV(r ? r : (int)(la - lb)); }
void imp__ZNKSs7compareEjjPKc(void) { char *a = S(0); u32 pos = ARG(1), n = ARG(2), l = LEN(a); if (pos > l) rt_unimpl("compare range", 0); if (n > l - pos) n = l - pos; const char *b = STR(3); u32 lb = strlen(b); int r = memcmp(a + pos, b, n < lb ? n : lb); RV(r ? r : (int)(n - lb)); }
void imp__ZNKSs4findEPKcjj(void) { char *a = S(0); u32 pos = ARG(2), n = ARG(3), l = LEN(a); const char *s = STR(1); if (n == 0) { RV(pos <= l ? pos : NPOS); return; } for (; pos + n <= l; pos++) if (!memcmp(a + pos, s, n)) { RV(pos); return; } RV(NPOS); }
void imp__ZNKSs4findEcj(void) { char *a = S(0); u32 pos = ARG(2), l = LEN(a); for (; pos < l; pos++) if (a[pos] == (char)ARG(1)) { RV(pos); return; } RV(NPOS); }
void imp__ZNKSs5rfindEcj(void) { char *a = S(0); u32 l = LEN(a); if (!l) { RV(NPOS); return; } u32 pos = ARG(2); if (pos > l - 1) pos = l - 1; for (;; pos--) { if (a[pos] == (char)ARG(1)) { RV(pos); return; } if (!pos) break; } RV(NPOS); }
void imp__ZNKSs13find_first_ofEPKcjj(void) { char *a = S(0); u32 pos = ARG(2), n = ARG(3), l = LEN(a); const char *s = STR(1); for (; pos < l; pos++) if (memchr(s, a[pos], n)) { RV(pos); return; } RV(NPOS); }
void imp__ZNKSs17find_first_not_ofEPKcjj(void) { char *a = S(0); u32 pos = ARG(2), n = ARG(3), l = LEN(a); const char *s = STR(1); for (; pos < l; pos++) if (!memchr(s, a[pos], n)) { RV(pos); return; } RV(NPOS); }
void imp__ZNKSs17find_first_not_ofEcj(void) { char *a = S(0); u32 pos = ARG(2), l = LEN(a); for (; pos < l; pos++) if (a[pos] != (char)ARG(1)) { RV(pos); return; } RV(NPOS); }
void imp__ZNKSs16find_last_not_ofEPKcjj(void) { char *a = S(0); u32 l = LEN(a); if (!l) { RV(NPOS); return; } u32 pos = ARG(2), n = ARG(3); if (pos > l - 1) pos = l - 1; const char *s = STR(1); for (;; pos--) { if (!memchr(s, a[pos], n)) { RV(pos); return; } if (!pos) break; } RV(NPOS); }
/* std::string is passed by invisible reference (non-trivial copy ctor): ARG(1) points at the string object, whose single member is the data pointer. Hashing the object address itself read LEN from garbage (up to 150 MB per call in Flash's settings panel -> 4 fps). */
void imp__ZNKSt3tr14hashISsEclESs(void) { char *a = S(1); u32 len = LEN(a), h = 0xc70f6907u ^ len; const u8 *d = (u8 *)a; u32 m = 0x5bd1e995; u32 n = len;
  for (; n >= 4; n -= 4, d += 4) { u32 k = d[0] | d[1] << 8 | d[2] << 16 | (u32)d[3] << 24; k *= m; k ^= k >> 24; k *= m; h *= m; h ^= k; }
  switch (n) { case 3: h ^= d[2] << 16; case 2: h ^= d[1] << 8; case 1: h ^= d[0]; h *= m; } h ^= h >> 13; h *= m; h ^= h >> 15; RV(h); }
void imp__ZSt20__throw_length_errorPKc(void) { rt_unimpl("throw_length_error", 0); }
void imp__ZSt20__throw_out_of_rangePKc(void) { rt_unimpl("throw_out_of_range", 0); }
/* ---- std::_Rb_tree helpers (node: color(0 red,1 black), parent, left, right) ---- */
#define COL(x) LD32((x))
#define PAR(x) LD32((x) + 4)
#define LFT(x) LD32((x) + 8)
#define RGT(x) LD32((x) + 12)
void imp__ZSt18_Rb_tree_incrementPSt18_Rb_tree_node_base(void) { u32 x = ARG(0);
  if (RGT(x)) { x = RGT(x); while (LFT(x)) x = LFT(x); } else { u32 y = PAR(x); while (x == RGT(y)) { x = y; y = PAR(y); } if (RGT(x) != y) x = y; } RV(x); }
void imp__ZSt18_Rb_tree_incrementPKSt18_Rb_tree_node_base(void) { imp__ZSt18_Rb_tree_incrementPSt18_Rb_tree_node_base(); }
void imp__ZSt18_Rb_tree_decrementPSt18_Rb_tree_node_base(void) { u32 x = ARG(0);
  if (COL(x) == 0 && PAR(PAR(x)) == x) x = RGT(x); else if (LFT(x)) { u32 y = LFT(x); while (RGT(y)) y = RGT(y); x = y; } else { u32 y = PAR(x); while (x == LFT(y)) { x = y; y = PAR(y); } x = y; } RV(x); }
void imp__ZSt18_Rb_tree_decrementPKSt18_Rb_tree_node_base(void) { imp__ZSt18_Rb_tree_decrementPSt18_Rb_tree_node_base(); }
static void rot_l(u32 x, u32 root) { u32 y = RGT(x); ST32(x + 12, LFT(y)); if (LFT(y)) ST32(LFT(y) + 4, x); ST32(y + 4, PAR(x));
  if (x == LD32(root)) ST32(root, y); else if (x == LFT(PAR(x))) ST32(PAR(x) + 8, y); else ST32(PAR(x) + 12, y); ST32(y + 8, x); ST32(x + 4, y); }
static void rot_r(u32 x, u32 root) { u32 y = LFT(x); ST32(x + 8, RGT(y)); if (RGT(y)) ST32(RGT(y) + 4, x); ST32(y + 4, PAR(x));
  if (x == LD32(root)) ST32(root, y); else if (x == RGT(PAR(x))) ST32(PAR(x) + 12, y); else ST32(PAR(x) + 8, y); ST32(y + 12, x); ST32(x + 4, y); }
/* void _Rb_tree_insert_and_rebalance(bool left, node *x, node *p, node &header) */
void imp__ZSt29_Rb_tree_insert_and_rebalancebPSt18_Rb_tree_node_baseS0_RS_(void) { u32 left = ARG(0) & 0xff, x = ARG(1), p = ARG(2), h = ARG(3), root = h + 4;
  ST32(x + 4, p); ST32(x + 8, 0); ST32(x + 12, 0); ST32(x, 0);
  if (left) { ST32(p + 8, x); if (p == h) { ST32(h + 4, x); ST32(h + 12, x); } else if (p == LD32(h + 8)) ST32(h + 8, x); }
  else { ST32(p + 12, x); if (p == LD32(h + 12)) ST32(h + 12, x); }
  while (x != LD32(root) && COL(PAR(x)) == 0) { u32 xpp = PAR(PAR(x));
    if (PAR(x) == LFT(xpp)) { u32 y = RGT(xpp); if (y && COL(y) == 0) { ST32(PAR(x), 1); ST32(y, 1); ST32(xpp, 0); x = xpp; }
      else { if (x == RGT(PAR(x))) { x = PAR(x); rot_l(x, root); } ST32(PAR(x), 1); ST32(PAR(PAR(x)), 0); rot_r(PAR(PAR(x)), root); } }
    else { u32 y = LFT(xpp); if (y && COL(y) == 0) { ST32(PAR(x), 1); ST32(y, 1); ST32(xpp, 0); x = xpp; }
      else { if (x == LFT(PAR(x))) { x = PAR(x); rot_r(x, root); } ST32(PAR(x), 1); ST32(PAR(PAR(x)), 0); rot_l(PAR(PAR(x)), root); } } }
  ST32(LD32(root), 1); }
/* node *_Rb_tree_rebalance_for_erase(node *z, node &header) */
void imp__ZSt28_Rb_tree_rebalance_for_erasePSt18_Rb_tree_node_baseRS_(void) { u32 z = ARG(0), h = ARG(1), root = h + 4, y = z, x = 0, xp = 0;
  if (!LFT(y)) x = RGT(y); else if (!RGT(y)) x = LFT(y); else { y = RGT(y); while (LFT(y)) y = LFT(y); x = RGT(y); }
  if (y != z) { ST32(LFT(z) + 4, y); ST32(y + 8, LFT(z));
    if (y != RGT(z)) { xp = PAR(y); if (x) ST32(x + 4, PAR(y)); ST32(PAR(y) + 8, x); ST32(y + 12, RGT(z)); ST32(RGT(z) + 4, y); } else xp = y;
    if (LD32(root) == z) ST32(root, y); else if (LFT(PAR(z)) == z) ST32(PAR(z) + 8, y); else ST32(PAR(z) + 12, y);
    ST32(y + 4, PAR(z)); u32 c = COL(y); ST32(y, COL(z)); ST32(z, c); y = z; }
  else { xp = PAR(y); if (x) ST32(x + 4, PAR(y));
    if (LD32(root) == z) ST32(root, x); else if (LFT(PAR(z)) == z) ST32(PAR(z) + 8, x); else ST32(PAR(z) + 12, x);
    if (LD32(h + 8) == z) { if (!RGT(z)) ST32(h + 8, PAR(z)); else { u32 m = x; while (LFT(m)) m = LFT(m); ST32(h + 8, m); } }
    if (LD32(h + 12) == z) { if (!LFT(z)) ST32(h + 12, PAR(z)); else { u32 m = x; while (RGT(m)) m = RGT(m); ST32(h + 12, m); } } }
  if (COL(y) != 0) {
    while (x != LD32(root) && (x == 0 || COL(x) == 1)) {
      if (x == LFT(xp)) { u32 w = RGT(xp); if (COL(w) == 0) { ST32(w, 1); ST32(xp, 0); rot_l(xp, root); w = RGT(xp); }
        if ((!LFT(w) || COL(LFT(w)) == 1) && (!RGT(w) || COL(RGT(w)) == 1)) { ST32(w, 0); x = xp; xp = PAR(xp); }
        else { if (!RGT(w) || COL(RGT(w)) == 1) { ST32(LFT(w), 1); ST32(w, 0); rot_r(w, root); w = RGT(xp); } ST32(w, COL(xp)); ST32(xp, 1); if (RGT(w)) ST32(RGT(w), 1); rot_l(xp, root); break; } }
      else { u32 w = LFT(xp); if (COL(w) == 0) { ST32(w, 1); ST32(xp, 0); rot_r(xp, root); w = LFT(xp); }
        if ((!RGT(w) || COL(RGT(w)) == 1) && (!LFT(w) || COL(LFT(w)) == 1)) { ST32(w, 0); x = xp; xp = PAR(xp); }
        else { if (!LFT(w) || COL(LFT(w)) == 1) { ST32(RGT(w), 1); ST32(w, 0); rot_l(w, root); w = LFT(xp); } ST32(w, COL(xp)); ST32(xp, 1); if (LFT(w)) ST32(LFT(w), 1); rot_r(xp, root); break; } } }
    if (x) ST32(x, 1); }
  RV(y); }
/* ---- glibc misc ---- */
void imp_getentropy(void) { u8 *b = PTR(0); for (u32 i = 0; i < ARG(1); i++) b[i] = rand(); RV(0); }
void imp_pthread_rwlock_init(void) { RV(0); }
void imp_pthread_rwlock_destroy(void) { RV(0); }
void imp_pthread_rwlock_rdlock(void) { RV(0); }
void imp_pthread_rwlock_wrlock(void) { RV(0); }
void imp_pthread_rwlock_unlock(void) { RV(0); }
void imp___register_atfork(void) { RV(0); }
void imp___cxa_finalize(void) { RV(0); }
void imp___cxa_allocate_exception(void) { rt_unimpl("__cxa_allocate_exception", 0); }
void imp___cxa_throw(void) { rt_unimpl("__cxa_throw", 0); }
void imp___cxa_begin_catch(void) { rt_unimpl("__cxa_begin_catch", 0); }
void imp___cxa_end_catch(void) { rt_unimpl("__cxa_end_catch", 0); }
void imp___gxx_personality_v0(void) { rt_unimpl("__gxx_personality_v0", 0); }
void imp__Unwind_Resume(void) { rt_unimpl("_Unwind_Resume", 0); }
void imp___memcpy_chk(void) { memcpy(PTR(0), PTR(1), ARG(2)); RV(ARG(0)); }
void imp___memmove_chk(void) { memmove(PTR(0), PTR(1), ARG(2)); RV(ARG(0)); }
void imp___memset_chk(void) { memset(PTR(0), ARG(1), ARG(2)); RV(ARG(0)); }
void imp___strcat_chk(void) { strcat(PTR(0), STR(1)); RV(ARG(0)); }
/* printf family _chk: (dst, [maxlen], flag, [dstlen], fmt, args...) ; args on emulated stack */
static int vfmt(char *dst, u32 max, const char *f, u32 ap);
void imp___sprintf_chk(void) { RV(vfmt(PTR(0), 0xffffffff, STR(3), esp + 4 + 16)); }
void imp___snprintf_chk(void) { RV(vfmt(PTR(0), ARG(1), STR(4), esp + 4 + 20)); }
void imp___printf_chk(void) { char b[2048]; vfmt(b, 2047, STR(1), esp + 4 + 8); fputs(b, stdout); RV(strlen(b)); }
void imp___fprintf_chk(void) { char b[2048]; vfmt(b, 2047, STR(2), esp + 4 + 12); fputs(b, (FILE *)PTR(0)); RV(strlen(b)); }
void imp___vsprintf_chk(void) { RV(vfmt(PTR(0), 0xffffffff, STR(3), LD32(esp + 4 + 16))); }
void imp___vsnprintf_chk(void) { RV(vfmt(PTR(0), ARG(1), STR(4), LD32(esp + 4 + 20))); }
void imp___vfprintf_chk(void) { char b[2048]; vfmt(b, 2047, STR(2), ARG(3)); fputs(b, (FILE *)PTR(0)); RV(strlen(b)); }
void imp___swprintf_chk(void) { RV(0); }
/* minimal printf engine over an emulated i386 va_list (ap = address of the next 4-byte slot) */
static int vfmt(char *dst, u32 max, const char *f, u32 ap) {
  char *o = dst; char *end = max == 0xffffffffu ? (char *)~0ul : dst + (max ? max - 1 : 0);
#define PUT(c) do { if (o < end) *o = (c); o++; } while (0)
  for (; *f; f++) { if (*f != '%') { PUT(*f); continue; } char spec[32]; int k = 0; spec[k++] = *f++;
    while (strchr("-+ #0123456789.*hlLqjzt", *f) && k < 28) { if (*f == '*') { k += snprintf(spec + k, 8, "%d", (int)LD32(ap)); ap += 4; f++; continue; } spec[k++] = *f++; }
    char c = *f; char t[512]; int n = 0; int ll = strstr(spec, "ll") || strchr(spec, 'q') || strchr(spec, 'j');
    if (c == '%') { PUT('%'); continue; }
    if (c == 's') { const char *s = (const char *)(unsigned long)LD32(ap); ap += 4; spec[k++] = 's'; spec[k] = 0; n = snprintf(t, sizeof t, spec, s ? s : "(null)"); }
    else if (strchr("diouxXc", c)) { spec[k++] = c; spec[k] = 0; if (ll) { u32 lo = LD32(ap), hi = LD32(ap + 4); ap += 8; n = snprintf(t, sizeof t, spec, ((unsigned long long)hi << 32) | lo); } else { n = snprintf(t, sizeof t, spec, LD32(ap)); ap += 4; } }
    else if (strchr("eEfgGaA", c)) { double d; memcpy(&d, (void *)(unsigned long)ap, 8); ap += 8; spec[k++] = c; spec[k] = 0; n = snprintf(t, sizeof t, spec, d); }
    else if (c == 'p') { n = snprintf(t, sizeof t, "0x%x", LD32(ap)); ap += 4; }
    else { t[0] = c; n = 1; }
    for (int i = 0; i < n && i < (int)sizeof t; i++) PUT(t[i]); }
  if (max) *(o < end ? o : end) = 0; return (int)(o - dst); }
void imp___xpg_strerror_r(void) { const char *m = strerror(ARG(0)); strncpy(PTR(1), m, ARG(2)); RV(0); }
void imp___isoc99_sscanf(void) { const char *s = STR(0), *f = STR(1); u32 ap = esp + 4 + 8; int n = 0;
  for (; *f; f++) { if (*f != '%') { if (isspace(*f)) { while (isspace(*s)) s++; } else if (*s == *f) s++; else break; continue; } f++;
    int lng = 0; while (*f == 'l') { lng++; f++; } char *e; if (*f == 'd' || *f == 'i') { long v = strtol(s, &e, 10); if (e == s) break; ST32(LD32(ap), v); ap += 4; s = e; n++; }
    else if (*f == 'u') { unsigned long v = strtoul(s, &e, 10); if (e == s) break; ST32(LD32(ap), v); ap += 4; s = e; n++; }
    else if (*f == 'x') { unsigned long v = strtoul(s, &e, 16); if (e == s) break; ST32(LD32(ap), v); ap += 4; s = e; n++; }
    else if (*f == 'f' || *f == 'g') { double v = strtod(s, &e); if (e == s) break; if (lng) memcpy((void *)(unsigned long)LD32(ap), &v, 8); else { float fv = v; memcpy((void *)(unsigned long)LD32(ap), &fv, 4); } ap += 4; s = e; n++; }
    else break; }
  RV(n); }
void imp_strtod(void) { char *e; double v = strtod(STR(0), &e); if (ARG(1)) ST32(ARG(1), (u32)(unsigned long)e); FPUSH(v); }
void imp_strspn(void) { RV(strspn(STR(0), STR(1))); }
void imp_strchrnul(void) { const char *s = STR(0); while (*s && *s != (char)ARG(1)) s++; RV(s); }
void imp_ceilf(void) { float f; memcpy(&f, (void *)(unsigned long)(esp + 4), 4); FPUSH((double)ceilf(f)); }
void imp_isalnum(void) { RV(isalnum(ARG(0))); }
void imp_isalpha(void) { RV(isalpha(ARG(0))); }
void imp_iscntrl(void) { RV(iscntrl(ARG(0))); }
void imp_isprint(void) { RV(isprint(ARG(0))); }
void imp_isxdigit(void) { RV(isxdigit(ARG(0))); }
void imp_setbuf(void) {}
void imp_clearerr(void) {}
void imp_ferror(void) { RV(0); }
void imp_fileno(void) { FILE *f = PTR(0); RV(f == stdin ? 0 : f == stdout ? 1 : f == stderr ? 2 : 3); }
void imp_getegid(void) { RV(0); }
void imp_getgid(void) { RV(0); }
void imp_backtrace(void) { RV(0); }
void imp_backtrace_symbols(void) { RV(0); }
void imp_syscall(void) { RV(-1); }
void imp_bsearch(void) { u32 key = ARG(0), base = ARG(1), n = ARG(2), sz = ARG(3), cmp = ARG(4), lo = 0, hi = n;
  while (lo < hi) { u32 mid = (lo + hi) / 2, e = base + mid * sz; esp -= 4; ST32(esp, e); esp -= 4; ST32(esp, key); esp -= 4; ST32(esp, 0); call_ind(cmp); esp += 8;
    int r = (int)eax; if (!r) { RV(e); return; } if (r < 0) hi = mid; else lo = mid + 1; } RV(0); }
void imp_open64(void) { imp_open(); }
void imp_lseek64(void) { long long o = ((long long)(s32)ARG(2) << 32) | ARG(1); long long r = lseek(ARG(0), o, ARG(3)); eax = (u32)r; edx = (u32)(r >> 32); }
void imp_mmap64(void) { imp_mmap(); }
void imp_freopen64(void) { RV(freopen(STR(0), STR(1), (FILE *)PTR(2))); }
void imp_readdir64(void) { RV(0); }

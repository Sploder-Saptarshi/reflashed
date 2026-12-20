/* Session 57 pilot: hand-written replacements for hot rasterizer routines of the lifted player (docs/NOTES.md "Session 57 (cont.): span-fill pilot").
   tools/handpatch.py renames the lifted definition (f_X -> f_X_lifted); the function here takes its name, so direct calls and the call_ind table
   reach it. rt_hand_set(0) (page query &hand=0) switches back to the lifted code at run time for side-by-side checks.
   Each routine follows the x86 instruction by instruction (same memory reads and writes, same callbacks in the same order, same arguments),
   but keeps its working values in locals instead of the x86 stack frame and skips the lazy flags. */
#include "rt.h"
#include "funcs.h"

int rt_hand_on = 1;
void rt_hand_set(int on) { rt_hand_on = on; }
static u32 hand_n, hand_fb;
u32 rt_hand_count(void) { return hand_n; }       /* calls that took the hand-written path */
u32 rt_hand_fallbacks(void) { return hand_fb; }  /* calls handed to the lifted code (untested paths) */

#undef LD8
#define LD8(a) (*(u8 *)(unsigned long)(u32)(a))   /* rt.h makes LD8 volatile only against null-address folding */
typedef u16x8 V;
#define VB(v) ((V){v, v, v, v, v, v, v, v})
static inline V ldcol(u32 L) { u64x2 t = { LD64(L + 12), 0 }; return (V)t; }   /* movq 0xc(L): 4 x u16 colour, high half zero */
static inline V blend(V acc, V col) {   /* pshuflw $0xff (alpha to lanes 0-3), 256 - a, pmullw acc, psrlw 8, paddw col, pand 0x00ff */
  V a = __builtin_shufflevector(col, col, 3, 3, 3, 3, 4, 5, 6, 7);
  return (((VB(256) - a) * acc >> 8) + col) & VB(255);
}
static inline V ldv(u32 p) { V v; __builtin_memcpy(&v, (const void *)(unsigned long)p, 16); return v; }
static inline void stv(u32 p, V v) { __builtin_memcpy((void *)(unsigned long)p, &v, 16); }

/* guest call: n args at sp (below the caller's frame), a return address, then the callee; esp restored afterwards */
static inline u32 gcall(u32 fn, int direct, u32 ret, u32 sp, int n, u32 a0, u32 a1, u32 a2, u32 a3, u32 a4, u32 a5, u32 a6) {
  u32 a[7] = { a0, a1, a2, a3, a4, a5, a6 };
  for (int i = 0; i < n; i++) ST32(sp + 4 * i, a[i]);
  esp = sp - 4; ST32(esp, ret);
  if (direct) f_0847b6bc(); else call_ind(fn);
  esp = sp + 0;   /* the callee's RET popped the return address */
  return eax;
}
#define CB3C(L, ret) gcall(LD32((L) + 0x3c), 0, ret, fr, 2, L, x, 0, 0, 0, 0, 0)   /* call *0x3c(L)(L, x): the layer computes its colour for this pixel */

/* f_0847ba0c: one pixel's colour from the anti-aliasing rows of a scanline coverage record S (arg0), pixel x (arg1), y (arg2), context (arg3).
   Layers hold a cached colour at +0xc (4 x u16, premultiplied, alpha in lane 3) for the pixel key at +4 ((y<<16)|x), type at +0x2e
   (0 solid; otherwise *0x3c recomputes the colour), +0x44 a clip/mask handler. Returns the sum over rows in xmm0. */
void f_0847ba0c_lifted(void);
void f_0847ba0c(void) {
  if (!rt_hand_on) { f_0847ba0c_lifted(); return; }
  hand_n++;
  u32 sp0 = esp, S = LD32(sp0 + 4), x = LD32(sp0 + 8), y = LD32(sp0 + 12), ctx = LD32(sp0 + 16);
  u32 key = (y << 16) | (x & 0xffff);
  u32 fr = sp0 - 0xac;           /* the original frame: push ebp/edi/esi/ebx, sub $0x9c; outgoing args at fr */
  u32 accp = sp0 - 4 - 0x28;     /* -0x28(%ebp): the accumulator, passed by pointer to the +0x44 handler and ctx->0xc8 */
  V acc = VB(0), total = VB(0);
  /* Two paths that no test movie reaches yet (corpus, render, renderstill, rasterpaths*, Sonic) go to the lifted code before any side effect:
     a type-3 layer in a row with handlers (S+0x13), and the no-layer sum with a row count other than 4. */
  if (LD8(S + 0x12)) {
    if (LD8(S + 0x13))
      for (u32 r = LD32(S + 12), r1 = r; r; ) {
        r--;
        if (r + 1 != r1 && !LD8(S + 0x11)) break;   /* only the rows the loop below visits */
        u32 c = LD8(S + 0x13 + r + 1), sl = S + 4 + (24 * r + 7 + c) * 4;
        for (u32 k = 0; k < c; k++) if (LD8(LD32(sl - 4 * k) + 0x2e) == 3) { hand_fb++; hand_n--; f_0847ba0c_lifted(); return; }
      }
  } else if (LD8(S + 0x11) && LD32(S + 12) != 4) { hand_fb++; hand_n--; f_0847ba0c_lifted(); return; }
  if (LD8(S + 0x12) == 0) goto no_layers;
  {
    u32 n = LD32(S + 12), p = S + 0x13 + n;
    for (;;) {
      if (n == 0) goto done;
      n--;
      u32 c = LD8(p), slot = S + 4 + (24 * n + 7 + c) * 4;
      if (LD8(S + 0x13) == 0) {   /* plain layers: no handlers, no context callback */
        if (c != 0) {
          u32 L = LD32(slot);
          if (LD32(L + 4) != key) { if (LD8(L + 0x2e)) CB3C(L, 0x847bea1u); ST32(L + 4, key); }
          acc = ldcol(L);
          if (c != 1) {
            u32 q = slot - 4, cnt = c - 1;
            for (u32 j = 0;;) {
              u32 L2 = LD32(q);
              if (LD32(L2 + 4) != key) { if (LD8(L2 + 0x2e)) CB3C(L2, 0x847bcb2u); ST32(L2 + 4, key); }
              acc = blend(acc, ldcol(L2));
              if (++j == cnt) break;
              q -= 4;
            }
          }
        }
      } else {
        u32 L = LD32(slot);
        if (LD8(L + 0x2e) != 8) { stv(accp, acc); gcall(LD32(ctx + 0xc8), 0, 0x847bcfbu, fr, 4, ctx, x, x + 1, accp, 0, 0, 0); acc = ldv(accp); }
        else acc = VB(0);
        u32 q = slot, rowbase = S + 36 + 96 * n;
        int k = (int)c;
        while (k > 0) {
          u32 L2 = LD32(q), t = LD8(L2 + 0x2e);
          if (t == 3) {   /* the layer takes the colour below it (acc) and recomputes */
            u64x2 a2 = (u64x2)acc; ST64(L2 + 12, a2[0]);
            CB3C(L2, 0x847bbdfu); acc = ldcol(L2); q -= 4; k--; continue;
          }
          if (LD32(L2 + 0x44) != 0) {
            stv(accp, acc);
            int r = (int)gcall(0, 1, 0x847bafcu, fr, 7, S, rowbase, (u32)k, x, key, accp, 0xffffffffu);
            acc = ldv(accp); q -= (u32)(k - r) * 4; k = r; continue;
          }
          if (LD32(L2 + 4) != key) { if (t != 0) CB3C(L2, 0x847bccfu); ST32(L2 + 4, key); }
          acc = blend(acc, ldcol(L2)); q -= 4; k--;
        }
      }
      total += acc;
      p--;
      if (LD8(S + 0x11) == 0) { total *= VB((u16)LD32(S + 12)); goto done; }
    }
  }
no_layers:
  if (LD8(S + 0x11) == 0) {
    u32 n = LD32(S + 12), L = LD32(S + (3 * n - 2) * 32 + 4);
    if (LD32(L + 4) != key) {
      if (LD8(L + 0x2e)) { CB3C(L, 0x847be75u); if (LD8(L + 0x2e) != 8) ST16(L + 0x12, 0xff); }
      ST32(L + 4, key); n = LD32(S + 12);
    }
    total = ldcol(L) * VB((u16)n);
    goto done;
  }
  {
    u32 n = LD32(S + 12);
    if (n == 4) {
      static const u32 off[4] = { 0x144, 0xe4, 0x84, 0x24 }, rets[4] = { 0x847beeeu, 0x847bf3bu, 0x847bf16u, 0x847bec6u };
      u32 Ls[4];
      for (int i = 0; i < 4; i++) {   /* rows 3..0, each slot read just before its check, as the x86 does */
        u32 L = Ls[i] = LD32(S + off[i]);
        if (LD32(L + 4) != key) {
          if (LD8(L + 0x2e)) { CB3C(L, rets[i]); if (LD8(L + 0x2e) != 8) ST16(L + 0x12, 0xff); }
          ST32(L + 4, key);
        }
      }
      total = ldcol(Ls[0]) + ldcol(Ls[1]) + ldcol(Ls[2]) + ldcol(Ls[3]);
      goto done;
    }
    total = VB(0);
    if (n == 0) goto done;
    n--;
    u32 q = S + 36 + 96 * n;
    for (;;) {
      u32 L = LD32(q);
      if (LD32(L + 4) != key) {
        if (LD8(L + 0x2e)) CB3C(L, 0x847bf68u);
        ST32(L + 4, key);
        if (LD8(L + 0x2e) != 8) ST16(L + 0x12, 0xff);
      }
      total += ldcol(L);
      q -= 0x60;
      if (n == 0) break;
      n--;
    }
  }
done:
  xmm[0] = (u64x2)total;
  esp = sp0 + 4;   /* ret */
}

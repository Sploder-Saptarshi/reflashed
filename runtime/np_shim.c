/* NPAPI "browser" side: NPN_* function table handed to the plugin's NP_Initialize. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "rt.h"
#define ARG(n) LD32(esp + 4 + 4 * (n))
#define RV(v) do { eax = (u32)(unsigned long)(v); } while (0)
__attribute__((import_module("env"), import_name("host_log"))) void host_log(const char *s);
__attribute__((import_module("env"), import_name("host_npn"))) u32 host_npn(u32 idx, u32 sp);
static void callN(u32 fn, int n, const u32 *a) {
  for (int i = n - 1; i >= 0; i--) { esp -= 4; ST32(esp, a[i]); }
  esp -= 4; ST32(esp, 0);
  call_ind(fn); esp += 4 * n;
}
#define NPN_BASE 0xf1000000u
static const char *NPN_NAMES[] = {"geturl","posturl","requeststream","newstream","write","destroystream","status","uagent","memalloc","memfree","memflush","reloadplugins","getJavaEnv","getJavaPeer","geturlnotify","posturlnotify","getvalue","setvalue","invalidaterect","invalidateregion","forceredraw","getstringidentifier","getstringidentifiers","getintidentifier","identifierisstring","utf8fromidentifier","intfromidentifier","createobject","retainobject","releaseobject","invoke","invokeDefault","evaluate","getproperty","setproperty","removeproperty","hasproperty","hasmethod","releasevariantvalue","setexception","pushpopupsenabledstate","poppopupsenabledstate","enumerate","pluginthreadasynccall","construct","getvalueforurl","setvalueforurl","getauthenticationinfo","scheduletimer","unscheduletimer","popupcontextmenu","convertpoint","handleevent","unfocusinstance","urlredirectresponse"};
#define NNPN (sizeof NPN_NAMES / sizeof *NPN_NAMES)
/* fill an NPNetscapeFuncs struct at addr: size, version, fake function addresses */
static u32 wl_mode = 1;
void rt_np_set_wl(u32 v) { wl_mode = v; }
void rt_np_fill_netscape(u32 addr) {
  memset((void *)(unsigned long)addr, 0, 4 + 4 * NNPN);
  *(u16 *)(unsigned long)addr = 4 + 4 * NNPN; *(u16 *)(unsigned long)(addr + 2) = 0x1b;
  for (u32 k = 0; k < NNPN; k++) ST32(addr + 4 + 4 * k, NPN_BASE + 16 * k);
}
static char *idents[4096]; static int nidents;
static u32 intern(const char *s) { for (int i = 0; i < nidents; i++) if (!strcmp(idents[i], s)) return (u32)(unsigned long)idents[i]; if (nidents < 4096) idents[nidents++] = strdup(s); return (u32)(unsigned long)idents[nidents - 1]; }
static const char *UA = "Mozilla/5.0 (X11; Linux i686) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/100.0 Safari/537.36";
#include <time.h>
typedef struct { u32 npp, ms, fn, id; int rep; double next; } NpTimer;
static NpTimer tms[32]; static int ntm, next_tm = 1;
static double np_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
static int np_inval;
int rt_np_inval(void) { int r = np_inval; np_inval = 0; return r; }
double rt_gtk_next(void);
/* ms until the next scheduled timer/source (0 if due, 1000 if none) */
int rt_wake_ms(void) { double t = np_now(), best = t + 1000; for (int i = 0; i < ntm; i++) if (tms[i].next < best) best = tms[i].next; double g = rt_gtk_next(); if (g < best) best = g; return best <= t ? 0 : (int)(best - t); }
/* fire due NPN_ScheduleTimer callbacks; returns number fired */
int rt_np_timers(void) {
  int n = 0; double t = np_now();
  for (int i = 0; i < ntm; i++) if (tms[i].next <= t) {
    NpTimer c = tms[i]; if (c.rep) tms[i].next = t + c.ms; else tms[i--] = tms[--ntm];
    u32 a[2] = { c.npp, c.id }; callN(c.fn, 2, a); n++;
  }
  return n;
}
/* URL requests made by the plugin (NPN_GetURL / GetURLNotify); the host answers them with streams */
typedef struct { u32 npp, notify; char url[512]; } NpReq;
static NpReq reqs[32]; static int nreq;
u32 rt_np_nreq(void) { return nreq; }
u32 rt_np_req_npp(u32 i) { return reqs[i].npp; }
u32 rt_np_req_notify(u32 i) { return reqs[i].notify; }
const char *rt_np_req_url(u32 i) { return reqs[i].url; }
void rt_np_req_clear(void) { nreq = 0; }
static void np_req(u32 npp, u32 url, u32 notify) {
  if (nreq >= 32) return; NpReq *r = &reqs[nreq++]; r->npp = npp; r->notify = notify;
  strncpy(r->url, (const char *)(unsigned long)url, 511); r->url[511] = 0;
  char b[600]; snprintf(b, sizeof b, "request url=%s", r->url); host_log(b);
}
int rt_npn_call(u32 t) {
  u32 k = (t - NPN_BASE) / 16;
  if (k >= NNPN) return 0;
  char b[96]; snprintf(b, sizeof b, "NPN_%s", NPN_NAMES[k]); host_log(b);
  eax = 0;
  switch (k) {
    case 0: np_req(ARG(0), ARG(1), 0); eax = 0; break;
    case 14: np_req(ARG(0), ARG(1), ARG(3)); eax = 0; break;
    case 18: case 19: case 20: np_inval = 1; break;
    case 7: RV(UA); break;
    case 8: RV(calloc(1, ARG(0) ? ARG(0) : 1)); break;
    case 9: free((void *)(unsigned long)ARG(0)); break;
    case 10: eax = 0; break;
    case 16: { u32 v = ARG(1) & 0xffffff, p = ARG(2); eax = 0; { char q[64]; snprintf(q, 64, "getvalue var=%u p=%x", v, p); host_log(q); }
      switch (v) { case 13: ST32(p, 2); break; case 14: ST32(p, 1); break; case 17: ST32(p, wl_mode); break; case 3: ST32(p, 0x400001); break; case 18: ST32(p, 0); break;
        case 2: ST32(p, 0x300000); break;
        case 22: ST32(p, (u32)(unsigned long)strdup("file://")); break;
        case 150: case 160: { static u32 cls, objs[2]; if (!cls) { cls = (u32)(unsigned long)calloc(1, 64); } u32 *o = &objs[v - 15]; if (!*o) { u32 ob = (u32)(unsigned long)calloc(1, 16); ST32(ob, cls); ST32(ob + 4, 1); *o = ob; } ST32(*o + 4, LD32(*o + 4) + 1); ST32(p, *o); break; }
        default: ST32(p, 0); eax = 1; } break; }
    case 17: eax = 0; break;
    case 21: RV(intern((const char *)(unsigned long)ARG(0))); break;
    case 22: { u32 n = ARG(1), arr = ARG(0), out = ARG(2); for (u32 i = 0; i < n; i++) ST32(out + 4 * i, intern((const char *)(unsigned long)LD32(arr + 4 * i))); break; }
    case 23: { char s[16]; snprintf(s, 16, "#%d", (int)ARG(0)); RV(intern(s)); break; }
    case 24: { const char *s = (const char *)(unsigned long)ARG(0); eax = !(s && s[0] == '#'); break; }
    case 25: RV(strdup((const char *)(unsigned long)ARG(0))); break;
    case 26: { const char *s = (const char *)(unsigned long)ARG(0); eax = s && s[0] == '#' ? atoi(s + 1) : 0; break; }
    case 27: { u32 cls = ARG(1); u32 obj; u32 alloc = cls ? LD32(cls + 4) : 0;
      if (alloc) { u32 a[2] = { ARG(0), cls }; callN(alloc, 2, a); obj = eax; } else obj = (u32)(unsigned long)calloc(1, 16);
      ST32(obj, cls); ST32(obj + 4, 1); RV(obj); break; }
    case 28: { u32 o = ARG(0); ST32(o + 4, LD32(o + 4) + 1); RV(o); break; }
    case 29: { u32 o = ARG(0); u32 rc = LD32(o + 4) - 1; ST32(o + 4, rc);
      if (!rc) { u32 cls = LD32(o), de = cls ? LD32(cls + 8) : 0; if (de) { u32 a[1] = { o }; callN(de, 1, a); } else free((void *)(unsigned long)o); } break; }
    case 33: { const char *nm = (const char *)(unsigned long)ARG(2); u32 r = ARG(3); const char *v = "file:///page.html"; fprintf(stderr, "getproperty %s\n", nm ? nm : "?"); if (nm && (!strcmp(nm,"top")||!strcmp(nm,"parent")||!strcmp(nm,"window")||!strcmp(nm,"self")||!strcmp(nm,"document"))) { static u32 wo; if (!wo) { wo = (u32)(unsigned long)calloc(1, 16); ST32(wo, 0); ST32(wo + 4, 1); } ST32(wo + 4, LD32(wo + 4) + 1); ST32(r, 6); ST32(r + 4, wo); eax = 1; break; } ST32(r, 5); ST32(r + 4, (u32)(unsigned long)strdup(v)); ST32(r + 8, strlen(v)); eax = 1; break; }
    case 43: { u32 a[1] = { ARG(2) }; callN(ARG(1), 1, a); break; }
    case 48: { if (ntm < 32) { NpTimer *t = &tms[ntm++]; t->npp = ARG(0); t->ms = ARG(1); t->rep = ARG(2) & 0xff; t->fn = ARG(3); t->id = next_tm++; t->next = np_now() + t->ms; RV(t->id); } break; }
    case 49: { u32 id = ARG(1); for (int i = 0; i < ntm; i++) if (tms[i].id == id) { tms[i] = tms[--ntm]; break; } break; }
    default: eax = 0;
  }
  esp += 4; return 1;
}

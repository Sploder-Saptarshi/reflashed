/* What a web page tells the plug-in and asks of it: the HTML parameters scale, salign, bgcolor, menu, wmode,
 * play and loop, and the methods scripts call on the movie's element (SetVariable, GotoFrame, TGetProperty,
 * ...). The player has the functions; the browser's plug-in, which AIR for iOS lacks, called them.
 * src/player/player.ts has the JavaScript side. */
#include <stddef.h>
#include <stdint.h>

typedef struct {
  void *p;
} Ref; /* MMgc::GCRef, passed as its pointer */

#define CP_DISPLAY 364 /* CorePlayer: its main window's DisplayList */
#define CP_SPLAYER 428 /* level 0's ScriptPlayer (its ScriptThread first) */
#define DL_MENU 481 /* DisplayList: Stage.showDefaultContextMenu */
#define DL_SCALE \
  788 /* scale mode (0 showAll, 1 noBorder, 2 exactFit, 3 noScale) | alignment (16 L, 32 R, 64 T, 128 B) */
#define ST_FLAGS 40 /* ScriptThread: 1 loop, 2 playing */
#define ST_FRAME 76 /* current frame, from 0 */
#define ST_FRAMES 96 /* how many */
#define SCO_CONTEXT 48 /* ScriptObject: SecurityContext */
int host_page_param(int which, char *buf, int n);
void _ZN11DisplayList18SetBackgroundColorE4SRGBi(void *dl, uint32_t rgb, int priority);
void _ZN11DisplayList24setTransparentBackgroundEb(void *dl, _Bool on);
void _ZN11DisplayList9SetCameraEi(void *dl, int quality);
void _ZN10CorePlayer13SetQualityStrEPKc(void *cp, const char *q);

char *_Z9CreateStrPKc(const char *s);

static int lower(int c) {
  return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int is(const char *a, const char *b) {
  while (*b && lower(*a) == *b) {
    a++, b++;
  }
  return !*a && !*b;
}

static int off(const char *s) {
  return is(s, "false") || is(s, "0") || is(s, "no");
}

static int color(const char *s, uint32_t *rgb) { /* #RRGGBB, as the plug-in: anything else is ignored */
  uint32_t v = 0;
  int n = 0;
  if (*s == '#') {
    s++;
  }
  for (; *s; s++, n++) {
    int c = lower(*s), d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (d < 0) {
      return 0;
    }
    v = v << 4 | d;
  }
  *rgb = v | 0xff000000;
  return n == 6;
}

static int scale_bits(const char *s) {
  return is(s, "noborder") ? 1 : is(s, "exactfit") ? 2 : is(s, "noscale") ? 3 : 0;
}

static int align_bits(const char *s) {
  int v = 0;
  for (; *s; s++) {
    int c = lower(*s);
    v |= c == 'l' ? 16 : c == 'r' ? 32 : c == 't' ? 64 : c == 'b' ? 128 : 0;
  }
  return v;
}

/* Relative addresses. The plug-in handed them to the browser as they were, which took them against the page
 * (FP35's CorePlayer::ResolveBrowserURL: "." or a directory in the base parameter come first); sounds and
 * videos go through ResolveURL, against the SWF or the base. AIR takes all of them against the SWF.
 * host_page_param 12: what stands in for the page, absolute, none for "." or a projector; 13: the base
 * parameter, absolute, unless "." */
#define CP_HAS_BASE 352
#define CP_BASE 2216
void _ZN13UrlResolution3SetEPKcPKS_b(void *u, const char *s, const void *base,
                                     _Bool f); /* on zeroed memory: its constructor */
void *_ZN13UrlResolutionD2Ev(void *u);

static int on_page(void *out, const char *url) {
  static char page[4096];
  static int n = -1;
  if (n < 0) {
    n = host_page_param(12, page, sizeof page);
  }
  if (n <= 0 || !url) {
    return 0;
  }
  _Alignas(8) char base[64] = {0};
  _ZN13UrlResolution3SetEPKcPKS_b(base, page, NULL, 0);
  __builtin_memset(out, 0, 64);
  _ZN13UrlResolution3SetEPKcPKS_b(out, url, base, 1);
  _ZN13UrlResolutionD2Ev(base);
  return 1;
}

void air_orig_ResolveBrowserURL(void *out, void *cp, const char *url, Ref context);

void _ZN10CorePlayer17ResolveBrowserURLEPKcN4MMgc5GCAPI5GCRefI15SecurityContextEE(void *out, void *cp,
                                                                                  const char *url,
                                                                                  Ref context) {
  if (!on_page(out, url)) {
    air_orig_ResolveBrowserURL(out, cp, url, context);
  }
}

/* AIR makes a request's address absolute with this one before the other sees it */
void air_orig_ResolveURL2(void *out, void *cp, const char *url, Ref context, _Bool b);

void _ZN10CorePlayer11ResolveURL2EPKcN4MMgc5GCAPI5GCRefI15SecurityContextEEb(void *out, void *cp,
                                                                             const char *url, Ref context,
                                                                             _Bool b) {
  if (!on_page(out, url)) {
    air_orig_ResolveURL2(out, cp, url, context, b);
  }
}

/* The window's render mode as the rasterizer and the presentation see it: 5 (a transparent window) for
 * wmode=transparent */
int _ZNK10coreplayer4View13GetRenderModeEv(void *view);

int air_view_mode(char *view) {
  char *dl = *(char **)(view + 36);
  return dl && dl[4] ? 5 : _ZNK10coreplayer4View13GetRenderModeEv(view);
}

/* forceScale and forceAlign, Ruffle's options, which sites set for it (Newgrounds): the page's scale mode or
 * alignment stays, whatever the movie sets. Flash had no such thing. Every setter writes the word, then calls
 * SetCamera. */
static int held, hold; /* the bits that stay (15 scale mode, 240 alignment), and what they are */
void air_orig_SetCamera(void *dl, int quality);

void _ZN11DisplayList9SetCameraEi(void *dl, int quality) {
  int *w = (int *)((char *)dl + DL_SCALE);
  if (held && (*w ^ hold) & held) {
    int all = held == 255;
    *w = (*w & ~held) | hold;
    if (all) {
      return;
    }
  }
  air_orig_SetCamera(dl, quality);
}

/* More of Ruffle's options, for sites that set them: a frame rate in place of the movie's own
 * (src/player/frame-loop.ts gives it before every turn), a longer or shorter limit for scripts
 * (jit/airjit.cpp has ActionScript 3's, src/player/host/host-options.ts ActionScript 1's), another version
 * number */
static char *page_cp;
extern int air_script_extra;
extern char air_fp_version[15]; /* desktop.c */
#define SP_RATE                                                                              \
  528 /* ScriptPlayer: frames a second, then milliseconds a frame (Stage.frameRate's setter) \
       */

__attribute__((export_name("air_page_rate"))) void air_page_rate(double fps) {
  char *root = page_cp ? *(char **)(page_cp + CP_SPLAYER) : NULL;
  if (!root || fps < .01) {
    return;
  }
  double v[2] = {fps, 1000 / fps};
  __builtin_memcpy(root + SP_RATE, v, sizeof v);
}

/* the word at DL_SCALE: black bars (letterbox) are the page's */
__attribute__((export_name("air_page_scale"))) int air_page_scale(void) {
  char *dl = page_cp ? *(char **)(page_cp + CP_DISPLAY) : NULL;
  return dl ? *(int *)(dl + DL_SCALE) : 0;
}

static int number(const char *s) {
  int v = 0;
  for (; *s >= '0' && *s <= '9' && v < 100000; s++) {
    v = v * 10 + *s - '0';
  }
  return v;
}

/* before the movie's first frame (navigate.c); its own scripts can change them later */
void air_page_look(void *cp) {
  char b[64], *dl = *(char **)((char *)cp + CP_DISPLAY);
  uint32_t rgb;
  page_cp = cp;
  if (!dl) {
    return;
  }
  if (host_page_param(19, b, sizeof b) > 0) {
    air_script_extra = (number(b) - 15) * 1000;
  }
  if (host_page_param(20, b, sizeof b) > 0) {
    int v = number(b), i = 4;
    if (v > 0 && v < 100) {
      if (v > 9) {
        air_fp_version[i++] = '0' + v / 10;
      }
      air_fp_version[i++] = '0' + v % 10;
      __builtin_memcpy(air_fp_version + i, ",0,0,0", 7);
    }
  }
  static char base[4096];
  if (host_page_param(13, base, sizeof base) > 0) {
    *(char **)((char *)cp + CP_BASE) = _Z9CreateStrPKc(base);
    ((char *)cp)[CP_HAS_BASE] = 1;
  }
  if (host_page_param(7, b, sizeof b) > 0) {
    *(int *)(dl + DL_SCALE) = (*(int *)(dl + DL_SCALE) & ~15) | scale_bits(b);
  }
  if (host_page_param(8, b, sizeof b) > 0) {
    *(int *)(dl + DL_SCALE) = (*(int *)(dl + DL_SCALE) & 15) | align_bits(b);
  }
  held = (host_page_param(17, b, sizeof b) > 0 ? 15 : 0) | (host_page_param(18, b, sizeof b) > 0 ? 240 : 0);
  hold = *(int *)(dl + DL_SCALE) & held;
  if (host_page_param(11, b, sizeof b) > 0 && is(b, "transparent")) {
    _ZN11DisplayList24setTransparentBackgroundEb(dl, 1); /* and no bgcolor */
  } else if (host_page_param(9, b, sizeof b) > 0 && color(b, &rgb)) {
    _ZN11DisplayList18SetBackgroundColorE4SRGBi(dl, rgb, 2); /* before the movie's own (1) */
  }
  if (host_page_param(10, b, sizeof b) > 0 && off(b)) {
    dl[DL_MENU] = 0;
  }
  if (host_page_param(16, b, sizeof b) > 0) {
    _ZN10CorePlayer13SetQualityStrEPKc(cp, b);
  }
  char *root = *(char **)((char *)cp + CP_SPLAYER);
  if (!root) {
    return;
  }
  if (host_page_param(14, b, sizeof b) > 0 && off(b)) {
    *(uint16_t *)(root + ST_FLAGS) &= ~2;
  }
  if (host_page_param(15, b, sizeof b) > 0 && off(b)) {
    *(uint16_t *)(root + ST_FLAGS) &= ~1;
  }
}

/* ---- the methods */
int air_enter_with(void (*fn)(void *cp, void *arg), void *arg); /* extif.c */
char *_ZN10CorePlayer11GetVariableEN4MMgc5GCAPI5GCRefI12ScriptThreadEEPc(void *cp, void *thread,
                                                                         const char *name);
void _ZN10CorePlayer11SetVariableEN4MMgc5GCAPI5GCRefI12ScriptThreadEEPcS5_(void *cp, void *thread,
                                                                           const char *name,
                                                                           const char *value);
char *_ZN10CorePlayer14GetPropertyStrEN4MMgc5GCAPI5GCRefI12ScriptThreadEEi(void *cp, void *thread, int prop);
void _ZN10CorePlayer14SetPropertyStrEN4MMgc5GCAPI5GCRefI12ScriptThreadEEiPc(void *cp, void *thread, int prop,
                                                                            const char *value);
void *
_ZN10CorePlayer16FindTargetThreadEN4MMgc5GCAPI5GCRefI12ScriptThreadEEPKc14SecurityAccessNS2_I15SecurityContextEE(
    void *cp, void *thread, const char *path, int access, void *context);
_Bool _ZN10CorePlayer9CallFrameEN4MMgc5GCAPI5GCRefI12ScriptThreadEEi(void *cp, void *thread, int frame);
void _ZN10CorePlayer9GotoFrameEi(void *cp, int frame);
void _ZN10CorePlayer9DoActionsEb(void *cp, _Bool b);
void _ZN10coreplayer4View11CheckUpdateEv(void *view);
void _ZN12ScriptThread4SeekEi(void *thread, int frame);
void _ZN12ScriptThread4PlayEb(void *thread, _Bool b);
void _ZN12ScriptThread8StopPlayEv(void *thread);
int _ZN12ScriptThread9FindLabelEPKcib(void *thread, const char *label, int from, _Bool exact);
char *_ZN12ScriptThread14FindFrameLabelEi(void *thread, int frame);
void _ZN11DisplayList4ZoomEi(void *dl, int percent);
void _ZN11DisplayList3PanElli(void *dl, int x, int y, int mode);
void _ZN11DisplayList11SetZoomRectEllll(void *dl, int l, int t, int r, int b);
void _ZN4MMgc12SystemDeleteEPv(void *p);
extern void *_ZN4MMgc11FixedMalloc9instancesE;
void *_ZN4MMgc11FixedMalloc14OutOfLineAllocEmNS_15FixedMallocOptsE(void *self, unsigned long n, int opts);
void *_ZN10URLRequestC1EP10CorePlayer(void *req, void *cp);
_Bool _ZN10CorePlayer13AddURLRequestEP10URLRequest(void *cp, void *req);

struct call {
  int op, n, res;
  const char *a, *b;
  int v[4];
  char *text;
};

static void *context(char *thread) {
  char *o = thread ? *(char **)(thread + 152) : NULL;
  return o ? *(void **)(o + SCO_CONTEXT) : NULL;
}

static void settle(char *cp) { /* what the call set off, as CorePlayer::GotoFrame ends */
  _ZN10CorePlayer9DoActionsEb(cp, 0);
  char *dl = *(char **)(cp + CP_DISPLAY);
  void *view = dl ? *(void **)(dl + 668) : NULL;
  if (view) {
    _ZN10coreplayer4View11CheckUpdateEv(view);
  }
}

static void run(void *core, void *p) {
  struct call *c = p;
  char *cp = core, *dl = *(char **)(cp + CP_DISPLAY), *root = *(char **)(cp + CP_SPLAYER), *t = root;
  if (!root || !dl) {
    return;
  }
  if (c->op >= 20) {
    t = _ZN10CorePlayer16FindTargetThreadEN4MMgc5GCAPI5GCRefI12ScriptThreadEEPKc14SecurityAccessNS2_I15SecurityContextEE(
        cp, root, c->a, 1, context(root));
    if (!t) {
      return;
    }
  }
  c->res = 1;
  switch (c->op) {
  case 1:
    c->text = _ZN10CorePlayer11GetVariableEN4MMgc5GCAPI5GCRefI12ScriptThreadEEPc(cp, root, c->a);
    c->res = !!c->text;
    break;
  case 2:
    _ZN10CorePlayer11SetVariableEN4MMgc5GCAPI5GCRefI12ScriptThreadEEPcS5_(cp, root, c->a, c->b);
    settle(cp);
    break;
  case 3: {
    int last = *(int *)(root + ST_FRAMES) - 1, f = c->n > last ? last : c->n;
    _ZN10CorePlayer9GotoFrameEi(cp, f < 0 ? 0 : f);
    break;
  }
  case 4: _ZN12ScriptThread4PlayEb(root, 1); break;
  case 5: _ZN12ScriptThread8StopPlayEv(root); break;
  case 6: c->res = *(uint16_t *)(root + ST_FLAGS) >> 1 & 1; break;
  case 7: c->res = *(int *)(root + ST_FRAMES); break;
  case 8: _ZN11DisplayList4ZoomEi(dl, c->n); break;
  case 9: _ZN11DisplayList3PanElli(dl, c->v[0], c->v[1], c->n); break;
  case 10: _ZN11DisplayList11SetZoomRectEllll(dl, c->v[0], c->v[1], c->v[2], c->v[3]); break;
  case 11: { /* LoadMovie: ActionGetURL's request, for a level */
    char *req = _ZN4MMgc11FixedMalloc14OutOfLineAllocEmNS_15FixedMallocOptsE(_ZN4MMgc11FixedMalloc9instancesE,
                                                                             88, 1);
    _ZN10URLRequestC1EP10CorePlayer(req, cp);
    *(char **)(req + 32) = _Z9CreateStrPKc(c->a);
    *(char **)(req + 36) = _Z9CreateStrPKc(c->b);
    *(void **)(req + 68) = context(root);
    c->res = _ZN10CorePlayer13AddURLRequestEP10URLRequest(cp, req);
    break;
  }
  case 12: {
    uint32_t rgb;
    if (color(c->a, &rgb)) {
      _ZN11DisplayList18SetBackgroundColorE4SRGBi(dl, rgb, 2);
    }
    break;
  }
  case 13:
    *(int *)(dl + DL_SCALE) = (*(int *)(dl + DL_SCALE) & ~15) | scale_bits(c->a);
    hold = *(int *)(dl + DL_SCALE) & held;
    _ZN11DisplayList9SetCameraEi(dl, 2);
    break;
  case 14:
    *(int *)(dl + DL_SCALE) = (*(int *)(dl + DL_SCALE) & 15) | align_bits(c->a);
    hold = *(int *)(dl + DL_SCALE) & held;
    _ZN11DisplayList9SetCameraEi(dl, 2);
    break;
  case 15: *(uint16_t *)(root + ST_FLAGS) = (*(uint16_t *)(root + ST_FLAGS) & ~1) | !!c->n; break;
  case 20: c->res = *(int *)(t + ST_FRAME); break;
  case 21: {
    char *l = _ZN12ScriptThread14FindFrameLabelEi(t, *(int *)(t + ST_FRAME));
    if (l) {
      c->text = _Z9CreateStrPKc(l);
    }
    break;
  }
  case 22:
    _ZN12ScriptThread4SeekEi(t, c->n < 0 ? 0 : c->n);
    settle(cp);
    break;
  case 23:
  case 28: {
    int f = _ZN12ScriptThread9FindLabelEPKcib(t, c->b, 0, 0);
    if (f < 0) {
      c->res = 0;
      break;
    }
    if (c->op == 23) {
      _ZN12ScriptThread4SeekEi(t, f);
    } else {
      _ZN10CorePlayer9CallFrameEN4MMgc5GCAPI5GCRefI12ScriptThreadEEi(cp, t, f);
    }
    settle(cp);
    break;
  }
  case 24: _ZN12ScriptThread4PlayEb(t, 1); break;
  case 25: _ZN12ScriptThread8StopPlayEv(t); break;
  case 26:
    c->text = _ZN10CorePlayer14GetPropertyStrEN4MMgc5GCAPI5GCRefI12ScriptThreadEEi(cp, t, c->n);
    c->res = !!c->text;
    break;
  case 27:
    _ZN10CorePlayer14SetPropertyStrEN4MMgc5GCAPI5GCRefI12ScriptThreadEEiPc(cp, t, c->n, c->b);
    settle(cp);
    break;
  case 29:
    _ZN10CorePlayer9CallFrameEN4MMgc5GCAPI5GCRefI12ScriptThreadEEi(cp, t, c->n);
    settle(cp);
    break;
  }
}
static struct call last;

/* op above; a, b strings, n a number, v four numbers for 9 and 10. The answer: a number, air_page_text() its
 * text (until the next call) */
__attribute__((export_name("air_page_call"))) int air_page_call(int op, const char *a, const char *b, int n,
                                                                int v0, int v1, int v2, int v3) {
  if (last.text) {
    _ZN4MMgc12SystemDeleteEPv(last.text);
  }
  last = (struct call){op, n, -1, a, b, {v0, v1, v2, v3}, NULL};
  air_enter_with(run, &last);
  return last.res;
}

__attribute__((export_name("air_page_text"))) const char *air_page_text(void) {
  return last.text;
}

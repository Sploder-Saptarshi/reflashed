/* What a web page tells the plug-in and asks of it: the HTML parameters scale, salign, bgcolor, menu, wmode,
 * play and loop, and the methods scripts call on the movie's element (SetVariable, GotoFrame, TGetProperty,
 * ...). The player has the functions; the browser's plug-in, which AIR for iOS lacks, called them.
 * src/player/player.ts has the JavaScript side. */
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"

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
void DisplayList_SetBackgroundColor(void *dl, uint32_t rgb, int priority);
void DisplayList_setTransparentBackground(void *dl, _Bool on);
void DisplayList_SetCamera(void *dl, int quality);
void CorePlayer_SetQualityStr(void *cp, const char *q);

char *CreateStr(const char *s);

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
void UrlResolution_Set(void *u, const char *s, const void *base,
                       _Bool f); /* on zeroed memory: its constructor */
void *UrlResolution_destroyBase(void *u);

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
  UrlResolution_Set(base, page, NULL, 0);
  __builtin_memset(out, 0, 64);
  UrlResolution_Set(out, url, base, 1);
  UrlResolution_destroyBase(base);
  return 1;
}

void air_orig_ResolveBrowserURL(void *out, void *cp, const char *url, Ref context);

void CorePlayer_ResolveBrowserURL(void *out, void *cp, const char *url, Ref context) {
  if (!on_page(out, url)) {
    air_orig_ResolveBrowserURL(out, cp, url, context);
  }
}

/* AIR makes a request's address absolute with this one before the other sees it */
void air_orig_ResolveURL2(void *out, void *cp, const char *url, Ref context, _Bool b);

void CorePlayer_ResolveURL2(void *out, void *cp, const char *url, Ref context, _Bool b) {
  if (!on_page(out, url)) {
    air_orig_ResolveURL2(out, cp, url, context, b);
  }
}

/* The window's render mode as the rasterizer and the presentation see it: 5 (a transparent window) for
 * wmode=transparent */
int View_GetRenderMode(void *view);

int reflashed_view_mode(char *view) {
  char *dl = *(char **)(view + 36);
  return dl && dl[4] ? 5 : View_GetRenderMode(view);
}

/* forceScale and forceAlign, Ruffle's options, which sites set for it (Newgrounds): the page's scale mode or
 * alignment stays, whatever the movie sets. Flash had no such thing. Every setter writes the word, then calls
 * SetCamera. */
static int held, hold; /* the bits that stay (15 scale mode, 240 alignment), and what they are */
void air_orig_SetCamera(void *dl, int quality);

void DisplayList_SetCamera(void *dl, int quality) {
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
 * (jit/interrupts.cpp has ActionScript 3's, src/player/host/host-options.ts ActionScript 1's), another
 * version number */
static char *page_cp;
extern int reflashed_script_extra;
extern char reflashed_fp_version[15]; /* capabilities.c */
#define SP_RATE                                                                              \
  528 /* ScriptPlayer: frames a second, then milliseconds a frame (Stage.frameRate's setter) \
       */

__attribute__((export_name("reflashed_page_rate"))) void reflashed_page_rate(double fps) {
  char *root = page_cp ? *(char **)(page_cp + CP_SPLAYER) : NULL;
  if (!root || fps < .01) {
    return;
  }
  double v[2] = {fps, 1000 / fps};
  __builtin_memcpy(root + SP_RATE, v, sizeof v);
}

/* the word at DL_SCALE: black bars (letterbox) are the page's */
__attribute__((export_name("reflashed_page_scale"))) int reflashed_page_scale(void) {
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

/* before the movie's first frame (navigation.c); its own scripts can change them later */
void reflashed_page_look(void *cp) {
  char b[64], *dl = *(char **)((char *)cp + CP_DISPLAY);
  uint32_t rgb;
  page_cp = cp;
  if (!dl) {
    return;
  }
  if (host_page_param(19, b, sizeof b) > 0) {
    reflashed_script_extra = (number(b) - 15) * 1000;
  }
  if (host_page_param(20, b, sizeof b) > 0) {
    int v = number(b), i = 4;
    if (v > 0 && v < 100) {
      if (v > 9) {
        reflashed_fp_version[i++] = '0' + v / 10;
      }
      reflashed_fp_version[i++] = '0' + v % 10;
      __builtin_memcpy(reflashed_fp_version + i, ",0,0,0", 7);
    }
  }
  static char base[4096];
  if (host_page_param(13, base, sizeof base) > 0) {
    *(char **)((char *)cp + CP_BASE) = CreateStr(base);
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
    DisplayList_setTransparentBackground(dl, 1); /* and no bgcolor */
  } else if (host_page_param(9, b, sizeof b) > 0 && color(b, &rgb)) {
    DisplayList_SetBackgroundColor(dl, rgb, 2); /* before the movie's own (1) */
  }
  if (host_page_param(10, b, sizeof b) > 0 && off(b)) {
    dl[DL_MENU] = 0;
  }
  if (host_page_param(16, b, sizeof b) > 0) {
    CorePlayer_SetQualityStr(cp, b);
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
int reflashed_enter_with(void (*fn)(void *cp, void *arg), void *arg); /* player_view.c */
char *CorePlayer_GetVariable(void *cp, void *thread, const char *name);
void CorePlayer_SetVariable(void *cp, void *thread, const char *name, const char *value);
char *CorePlayer_GetPropertyStr(void *cp, void *thread, int prop);
void CorePlayer_SetPropertyStr(void *cp, void *thread, int prop, const char *value);
void *CorePlayer_FindTargetThread(void *cp, void *thread, const char *path, int access, void *context);
_Bool CorePlayer_CallFrame(void *cp, void *thread, int frame);
void CorePlayer_GotoFrame(void *cp, int frame);
void CorePlayer_DoActions(void *cp, _Bool b);
void View_CheckUpdate(void *view);
void ScriptThread_Seek(void *thread, int frame);
void ScriptThread_Play(void *thread, _Bool b);
void ScriptThread_StopPlay(void *thread);
int ScriptThread_FindLabel(void *thread, const char *label, int from, _Bool exact);
char *ScriptThread_FindFrameLabel(void *thread, int frame);
void DisplayList_Zoom(void *dl, int percent);
void DisplayList_Pan(void *dl, int x, int y, int mode);
void DisplayList_SetZoomRect(void *dl, int l, int t, int r, int b);
void SystemDelete(void *p);
extern void *FixedMalloc_instances;
void *FixedMalloc_OutOfLineAlloc(void *self, unsigned long n, int opts);
void *URLRequest_construct(void *req, void *cp);
_Bool CorePlayer_AddURLRequest(void *cp, void *req);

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
  CorePlayer_DoActions(cp, 0);
  char *dl = *(char **)(cp + CP_DISPLAY);
  void *view = dl ? *(void **)(dl + 668) : NULL;
  if (view) {
    View_CheckUpdate(view);
  }
}

static void run(void *core, void *p) {
  struct call *c = p;
  char *cp = core, *dl = *(char **)(cp + CP_DISPLAY), *root = *(char **)(cp + CP_SPLAYER), *t = root;
  if (!root || !dl) {
    return;
  }
  if (c->op >= 20) {
    t = CorePlayer_FindTargetThread(cp, root, c->a, 1, context(root));
    if (!t) {
      return;
    }
  }
  c->res = 1;
  switch (c->op) {
  case 1:
    c->text = CorePlayer_GetVariable(cp, root, c->a);
    c->res = !!c->text;
    break;
  case 2:
    CorePlayer_SetVariable(cp, root, c->a, c->b);
    settle(cp);
    break;
  case 3: {
    int last = *(int *)(root + ST_FRAMES) - 1, f = c->n > last ? last : c->n;
    CorePlayer_GotoFrame(cp, f < 0 ? 0 : f);
    break;
  }
  case 4: ScriptThread_Play(root, 1); break;
  case 5: ScriptThread_StopPlay(root); break;
  case 6: c->res = *(uint16_t *)(root + ST_FLAGS) >> 1 & 1; break;
  case 7: c->res = *(int *)(root + ST_FRAMES); break;
  case 8: DisplayList_Zoom(dl, c->n); break;
  case 9: DisplayList_Pan(dl, c->v[0], c->v[1], c->n); break;
  case 10: DisplayList_SetZoomRect(dl, c->v[0], c->v[1], c->v[2], c->v[3]); break;
  case 11: { /* LoadMovie: ActionGetURL's request, for a level */
    char *req = FixedMalloc_OutOfLineAlloc(FixedMalloc_instances, 88, 1);
    URLRequest_construct(req, cp);
    *(char **)(req + 32) = CreateStr(c->a);
    *(char **)(req + 36) = CreateStr(c->b);
    *(void **)(req + 68) = context(root);
    c->res = CorePlayer_AddURLRequest(cp, req);
    break;
  }
  case 12: {
    uint32_t rgb;
    if (color(c->a, &rgb)) {
      DisplayList_SetBackgroundColor(dl, rgb, 2);
    }
    break;
  }
  case 13:
    *(int *)(dl + DL_SCALE) = (*(int *)(dl + DL_SCALE) & ~15) | scale_bits(c->a);
    hold = *(int *)(dl + DL_SCALE) & held;
    DisplayList_SetCamera(dl, 2);
    break;
  case 14:
    *(int *)(dl + DL_SCALE) = (*(int *)(dl + DL_SCALE) & 15) | align_bits(c->a);
    hold = *(int *)(dl + DL_SCALE) & held;
    DisplayList_SetCamera(dl, 2);
    break;
  case 15: *(uint16_t *)(root + ST_FLAGS) = (*(uint16_t *)(root + ST_FLAGS) & ~1) | !!c->n; break;
  case 20: c->res = *(int *)(t + ST_FRAME); break;
  case 21: {
    char *l = ScriptThread_FindFrameLabel(t, *(int *)(t + ST_FRAME));
    if (l) {
      c->text = CreateStr(l);
    }
    break;
  }
  case 22:
    ScriptThread_Seek(t, c->n < 0 ? 0 : c->n);
    settle(cp);
    break;
  case 23:
  case 28: {
    int f = ScriptThread_FindLabel(t, c->b, 0, 0);
    if (f < 0) {
      c->res = 0;
      break;
    }
    if (c->op == 23) {
      ScriptThread_Seek(t, f);
    } else {
      CorePlayer_CallFrame(cp, t, f);
    }
    settle(cp);
    break;
  }
  case 24: ScriptThread_Play(t, 1); break;
  case 25: ScriptThread_StopPlay(t); break;
  case 26:
    c->text = CorePlayer_GetPropertyStr(cp, t, c->n);
    c->res = !!c->text;
    break;
  case 27:
    CorePlayer_SetPropertyStr(cp, t, c->n, c->b);
    settle(cp);
    break;
  case 29:
    CorePlayer_CallFrame(cp, t, c->n);
    settle(cp);
    break;
  }
}
static struct call last;

/* op above; a, b strings, n a number, v four numbers for 9 and 10. The answer: a number,
 * reflashed_page_text() its text (until the next call) */
__attribute__((export_name("reflashed_page_call"))) int
reflashed_page_call(int op, const char *a, const char *b, int n, int v0, int v1, int v2, int v3) {
  if (last.text) {
    SystemDelete(last.text);
  }
  last = (struct call){op, n, -1, a, b, {v0, v1, v2, v3}, NULL};
  reflashed_enter_with(run, &last);
  return last.res;
}

__attribute__((export_name("reflashed_page_text"))) const char *reflashed_page_text(void) {
  return last.text;
}

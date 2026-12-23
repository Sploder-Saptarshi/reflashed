/* ExternalInterface for the AIR player in the browser. AIR for iOS compiles the platform side out
 * (ExternalInterface::available is false, CTPlayer::CallOut/EvalJS/AddCallback are empty);
 * native/retarget/ir-patches.txt renames those definitions so these take their place. The XML in both
 * directions is Flash's own
 * (<invoke name=...><arguments>...</arguments></invoke>, results as <string>, <number>, <object>, ...); the
 * host (src/player/host/page/external-interface.ts) turns it into page JavaScript calls and back.
 *
 * Page -> ActionScript: reflashed_ei_callin(xml) enters the player (native/retarget/keyboard_events.py
 * mode 4) and hands the request to ExternalInterfaceGlobalData::CallIn, which finds the callback that
 * addCallback registered. */
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"
size_t strlen(const char *);

int host_ei_callout(const char *xml, int n); /* -> length of the result XML, kept by the host */
int host_ei_eval(const char *js, int n); /* -> length of the result string */
void host_ei_result(char *buf, int n); /* copies the last result */
void host_ei_add_callback(const char *name, int n);

void *SystemNew(size_t, int);

static char *take_result(int n) { /* the caller frees it with MMgc::SystemDelete */
  if (n < 0) {
    return NULL;
  }
  char *b = SystemNew((size_t)n + 1, 0);
  if (!b) {
    return NULL;
  }
  host_ei_result(b, n);
  b[n] = 0;
  return b;
}

int CorePlayer_GetAllowNetworking(void *player);  // 0: "all"

_Bool ExternalInterface_available(void *player) {
  return CorePlayer_GetAllowNetworking(player) == 0;
}

char *CTPlayer_CallOut(void *self, const char *xml) {
  (void)self;
  return xml ? take_result(host_ei_callout(xml, (int)strlen(xml))) : NULL;
}

char *CTPlayer_EvalJS(void *self, const char *js) {
  (void)self;
  return js ? take_result(host_ei_eval(js, (int)strlen(js))) : NULL;
}

void CTPlayer_AddCallback(void *self, const char *name) {
  (void)self;
  if (name) {
    host_ei_add_callback(name, (int)strlen(name));
  }
}

/* ---- running code inside the player (see keyboard_events.py) */
void reflashed_key_event(void *player, void *arg, int mode);
void *runtime_AIRRuntime_getRuntime(void);
static void (*entered_fn)(void *);
static void *entered_view; /* the stage's coreplayer::View, while a call runs entered */

_Bool reflashed_entered_cb(void *view, void *arg, void *unused) {
  (void)unused;
  entered_view = view;
  if (entered_fn) {
    entered_fn(arg);
  }
  return 0;
}

static int reflashed_enter(void (*fn)(void *), void *arg) {
  char *rt = runtime_AIRRuntime_getRuntime();
  void *player = rt ? *(void **)(rt + 52) : NULL; /* AIRRuntime's CTPlayer (CorePlayer at offset 0) */
  if (!player) {
    return 0;
  }
  void (*prev)(void *) = entered_fn;
  entered_fn = fn;
  reflashed_key_event(player, arg, 4);
  entered_fn = prev;
  return 1;
}

/* the same for other files: fn(player, arg) */
struct with {
  void (*fn)(void *, void *);
  void *arg;
};

static void do_with(void *p) {
  struct with *w = p;
  void *v = entered_view;
  if (v) {
    w->fn(*(void **)((char *)v + 32), w->arg);
  }
}

int reflashed_enter_with(void (*fn)(void *, void *), void *arg) {
  struct with w = {fn, arg};
  return reflashed_enter(do_with, &w);
}

void *CorePlayer_GetExternalInterfaceGlobalData(void *core);
char *_ZN27ExternalInterfaceGlobalDataCallIn(void *gd, char *xml, void *args) __asm__(
    "_ZN27ExternalInterfaceGlobalData6CallInEPcN4MMgc5GCAPI5GCRefIN7avmplus11ArrayObjectEEE");

struct callin {
  char *xml;
  char *result;
};

static void do_callin(void *p) {
  struct callin *c = p;
  char *rt = runtime_AIRRuntime_getRuntime();
  void *core = *(void **)(rt + 52);
  void *gd = CorePlayer_GetExternalInterfaceGlobalData(core);
  c->result = gd ? _ZN27ExternalInterfaceGlobalDataCallIn(gd, c->xml, NULL) : NULL;
}

/* exported: the request XML in wasm memory -> the result XML (owned by the player; NULL when nothing
 * answered) */
char *reflashed_ei_callin(char *xml) {
  struct callin c = {xml, NULL};
  return reflashed_enter(do_callin, &c) ? c.result : NULL;
}

/* ExternalInterface.objectID: the id of the element the player sits in (the caller keeps no copy) */
int host_ei_object_id(char *buf, int n);

char *ExternalInterface_get__objectID(void *player, _Bool b) {
  static char id[256];
  (void)player;
  (void)b;
  return host_ei_object_id(id, sizeof id) > 0 ? id : NULL;
}

/* ---- mouse input: the desktop player's coreplayer::View entry points, which AIR keeps (its iOS touch code
   calls them through CTPlayer::PostMouseEvent for the left button). x, y are view pixels (the canvas's
   drawing buffer). */
_Bool View_MouseMove(void *view, int x, int y, _Bool down, _Bool b);
_Bool View_MouseDown(void *view, int x, int y, int n);
_Bool View_MouseUp(void *view, int x, int y, int n);
_Bool View_RightMouseDown(void *view, int x, int y, int n);
_Bool View_RightMouseUp(void *view, int x, int y, int n);
_Bool View_MiddleMouseDown(void *view, int x, int y, int n);
_Bool View_MiddleMouseUp(void *view, int x, int y, int n);
/* the cursor for what is under the mouse now (hand over buttons and links, I-beam over text): AIR for iOS
   never asks, having no cursor, so it is worked out after every mouse event (platform/page/cursor.c shows it) */
int View_CalculateCursor(void *view);
void reflashed_cursor_show(int type);

static void update_cursor(void) {
  void *v = entered_view;
  if (!v) {
    return;
  }
  reflashed_cursor_show(View_CalculateCursor(v));
}

struct mouse {
  int type, x, y, buttons;
};

int PlayerAvmCore_constant(void *core, int c);
_Bool air_orig_DispatchMouseEvent(void *o, void *type, _Bool b, _Bool c, double x, double y, void *rel, int d,
                                  int e, _Bool *f, _Bool g);
_Bool EventDispatcherObject_HasAnyEventListeners(void *o, void *type, _Bool b);
static void *cm_watch, *cm_down, *cm_click;
static int cm_seen, cm_taken, cm_heard;
static void *cm_target;
void reflashed_ctxmenu_open(void *cp, char *dl, int x, int y, void *target);

_Bool EventDispatcherObject_DispatchMouseEvent(void *o, void *type, _Bool b, _Bool c, double x, double y,
                                               void *rel, int d, int e, _Bool *f, _Bool g) {
  /* Flash Player's DispatchMouseEvent has one step AIR's lacks: a rightMouseDown whose path has a rightClick
     listener counts as handled, so the movie gets the click and the player shows no menu */
  if (cm_watch && type == cm_down && EventDispatcherObject_HasAnyEventListeners(o, cm_click, 0)) {
    cm_taken = 1;
  }
  if (cm_watch && type == cm_down && EventDispatcherObject_HasAnyEventListeners(o, cm_down, 0)) {
    cm_heard = 1;
  }
  if (cm_watch && type == cm_watch) {
    if (cm_taken) {
      return 0;
    }
    cm_seen = 1;
    _Bool off = f && *f;
    cm_target = o;
    _Bool r = air_orig_DispatchMouseEvent(o, type, b, c, x, y, rel, d, e, &off, g);
    if (off) {
      cm_target = NULL;
    }
    if (f) {
      *f = off;
    }
    return r;
  }
  return air_orig_DispatchMouseEvent(o, type, b, c, x, y, rel, d, e, f, g);
}

/* after a right button press: 1 if Flash Player would open its context menu (see reflashed_ctxmenu_items for
 * the movie's) */
int reflashed_ctxmenu_wanted(void) {
  return cm_seen;
}

/* the mouse wheel: AIR for iOS has no View::MouseWheel, so this does Flash Player's part.
   MouseEvent.MOUSE_WHEEL goes to the object under the mouse (the stage's root when there is none) with the
   delta in lines (3 a notch on Windows), and a TextField there with mouseWheelEnabled scrolls by it. */
int DisplayList_HitButton(void *dl, int *pt, _Bool b);
void *SObject_GetDisplayObject(void *so);
void RichEdit_SetVScrollIndex(void *re, int line);
void SObject_Modify(void *so, int how, _Bool *b);
#define RE_VSCROLL 68 /* RichEdit: the first line shown, from 0 */
/* TextField.mouseWheelEnabled: AIR for iOS's accessors are stubs (false, nothing kept); here it is true
   unless a movie turned it off for that field (a short list of such fields) */
static void *wheel_off[64];
static int wheel_off_n;

_Bool TextFieldObject_get_mouseWheelEnabled(void *t) {
  for (int i = 0; i < 64; i++) {
    if (wheel_off[i] == t) {
      return 0;
    }
  }
  return 1;
}

void TextFieldObject_set_mouseWheelEnabled(void *t, _Bool on) {
  for (int i = 0; i < 64; i++) {
    if (wheel_off[i] == t) {
      if (on) {
        wheel_off[i] = 0;
      }
      return;
    }
  }
  if (!on) {
    wheel_off[wheel_off_n++ % 64] = t;
  }
}

/* The same for an AS2 text field, whose property AIR lists without code behind it (NativeTextField's natives
   57 and 58): a free bit in the field's RichEdit. */
#define RE_WHEEL_OFF 0x40000000

typedef struct {
  void *core;
  uint32_t thread;
  int argc;
  int *argv;
  _Bool isNew;
  int ret, self, id;
} NativeInfo;

void *CorePlayer_ToObject(void *cp, const int *atom);
_Bool CorePlayer_ToBoolean(void *cp, const int *atom);
void ScriptAtom_SetBoolean(int *a, _Bool b);
void air_orig_NativeTextField(NativeInfo *ni);
static char *rich_edit(void *so);

void NativeTextField_DispatchProc(NativeInfo *ni) {
  if (ni->id != 57 && ni->id != 58) {
    air_orig_NativeTextField(ni);
    return;
  }
  void *o = CorePlayer_ToObject(ni->core, &ni->self);
  char *th = o && *((unsigned char *)o + 81) == 2
                 ? (*(void *(***)(void *))o)[4](o)
                 : NULL; /* 81: the object's type, 2 a text field; its clip */
  char *re = th ? rich_edit(*(void **)(th + 56)) : NULL;
  if (!re) {
    return;
  }
  if (ni->id == 57) {
    ScriptAtom_SetBoolean(&ni->ret, !(*(int *)(re + 8) & RE_WHEEL_OFF));
  } else if (ni->argc > 0) {
    _Bool on = CorePlayer_ToBoolean(ni->core, ni->argv);
    *(int *)(re + 8) = (*(int *)(re + 8) & ~RE_WHEEL_OFF) | (on ? 0 : RE_WHEEL_OFF);
  }
}

#define SO_CHAR 28 /* SObject: its SCharacter */
#define CH_TYPE 256 /* SCharacter: type (9 edit text) */
#define DL_ROOT 328 /* DisplayList: the root SObject (armv7 layout) */
#define K_MOUSE_WHEEL 53
void *ScriptAtom_construct(int *a);
void *ScriptAtom_destroy(int *a);
void ScriptAtom_SetNumber(int *a, double d, void *cp);
_Bool CorePlayer_InvokeListenerScripts(void *cp, const char *obj, const char *fn, int *args, int n, _Bool a,
                                       _Bool b, void *dl);
char *DisplayList_HitTest(void *dl, int *pt);
void ScriptAtom_SetMovieClip(int *a, void *thread);
void *SObject_GetOwnerThread(void *so);

static void wheel(void *v, int x, int y, int delta) {
  void *dl = *(void **)((char *)v + 36), *cp = *(void **)((char *)v + 32);
  if (!dl || !cp || !delta) {
    return;
  }
  int pt[2] = {x, y};
  void *volatile so = (void *)(uintptr_t)DisplayList_HitButton(
      dl, pt, 0); /* volatile: on the stack, where the collector sees it while the movie's handler runs */
  if (!so) {
    so = *(void **)((char *)dl + DL_ROOT);
  }
  void *d = so ? SObject_GetDisplayObject(so) : NULL;
  _Bool cancelled = 0;
  if (d) {
    air_orig_DispatchMouseEvent(
        d, (void *)(uintptr_t)PlayerAvmCore_constant(*(void **)((char *)cp + 60), K_MOUSE_WHEEL), 1, 0, x, y,
        NULL, delta, 0, &cancelled, 0);
  }
  void *ch = so ? *(void **)((char *)so + SO_CHAR) : NULL;
  char *re = rich_edit(so);
  if (ch && re && *(int *)((char *)ch + CH_TYPE) == 9 && (!d || TextFieldObject_get_mouseWheelEnabled(d)) &&
      !(*(int *)(re + 8) & RE_WHEEL_OFF)) { /* an edit text; AS2's have no display object */
    int line = *(int *)(re + RE_VSCROLL) - delta;
    RichEdit_SetVScrollIndex(re, line < 0 ? 0 : line);
    SObject_Modify(so, 1, NULL); /* TextField.scrollV = */
  }
  /* ActionScript 2: Mouse listeners' onMouseWheel(delta, the clip under the mouse), after the text has
   * scrolled (View::MouseWheel) */
  int args[2];
  ScriptAtom_construct(&args[0]);
  ScriptAtom_construct(&args[1]);
  ScriptAtom_SetNumber(&args[0], delta, cp);
  int at[2] = {x, y};
  char *top = DisplayList_HitTest(dl, at);
  void *volatile thread = top ? SObject_GetOwnerThread(top) : NULL;
  if (thread) {
    ScriptAtom_SetMovieClip(&args[1], thread);
  }
  CorePlayer_InvokeListenerScripts(cp, "Mouse", "onMouseWheel", args, 2, 0, 1, dl);
  ScriptAtom_destroy(&args[1]);
  ScriptAtom_destroy(&args[0]);
}

/* a right press on text, as Flash Player's: on a selectable field without the focus it gives it the focus and
   the caret (View::RightMouseDown does that) and shows no menu; on the focused field the menu is the Edit
   menu */
#define DL_FOCUS 828 /* DisplayList: GCWeakRef to the focused SObject */
#define SO_AUX 148 /* SObject: SObjectAuxiliaryData*, bit 0 a flag */
#define AUX_EDIT 24 /* its RichEdit */
#define RE_FLAGS 8 /* RichEdit: 4096 not selectable */
void *GCWeakRef_get(void *ref);
int reflashed_edit_items(void *re);
void reflashed_edit_do(void *re, int item);

static void *focus(void *dl) {
  void *r = dl ? *(void **)((char *)dl + DL_FOCUS) : NULL;
  return r ? GCWeakRef_get(r) : NULL;
}

static char *rich_edit(void *so) {
  char *aux = so ? (char *)(*(uintptr_t *)((char *)so + SO_AUX) & ~(uintptr_t)1) : NULL;
  return aux ? *(char **)(aux + AUX_EDIT) : NULL;
}

static void *field(void *so) { /* a selectable text field's RichEdit */
  void *ch = so ? *(void **)((char *)so + SO_CHAR) : NULL;
  if (!ch || *(int *)((char *)ch + CH_TYPE) != 9) {
    return NULL;
  }
  char *re = rich_edit(so);
  return re && !(*(int *)(re + RE_FLAGS) & 4096) ? re : NULL;
}

static int
    cm_edit; /* the last right press was on the focused field: its Edit menu's items (textdraw.c), else 0 */

int reflashed_ctxmenu_edit(void) {
  return cm_edit;
}

void View_CancelCapture(void *v, _Bool leave);
void *SObject_GetDisplayObject(void *so);
#define SO_PARENT 12 /* SObject */

static void do_mouse(void *p) {
  struct mouse *m = p;
  void *v = entered_view;
  if (!v) {
    return;
  }
  static int lx = -99999999, ly;
  int moved = m->x != lx || m->y != ly;
  lx = m->x;
  ly = m->y; /* a click where the mouse already is brings no mouseMove */
  int clicks = m->type >= 1 && m->type <= 6 && m->buttons >> 8 ? m->buttons >> 8 : 1;
  switch (m->type) {
  case 0:
    if (moved) {
      View_MouseMove(v, m->x, m->y, (m->buttons & 1) != 0, 0);
    }
    break;
  case 1:
    if (moved) {
      View_MouseMove(v, m->x, m->y, 1, 0);
    }
    View_MouseDown(v, m->x, m->y, clicks);
    break;
  case 2: View_MouseUp(v, m->x, m->y, clicks); break;
  case 3: { /* note whether the click sends MouseEvent.CONTEXT_MENU (AIR skips it when the movie listens for
               rightMouseDown) */
    void *cp = *(void **)((char *)v + 32);
#define NAME(k) ((void *)(uintptr_t)PlayerAvmCore_constant(*(void **)((char *)cp + 60), k))
    cm_watch = NAME(54);
    cm_down = NAME(49);
    cm_click = NAME(13); /* contextMenu, rightMouseDown, rightClick */
    cm_seen = cm_taken = cm_heard = cm_edit = 0;
    cm_target = NULL;
    void *dl = *(void **)((char *)v + 36), *had = focus(dl);
    View_RightMouseDown(v, m->x, m->y, clicks);
    /* A button of ActionScript 1 or 2 (a clip with onRelease too) has no ActionScript 3 object, and AIR then
       sends no event: Flash Player shows the menu there as well. The nearest parent that has an object gets
       the event. */
    if (!cm_seen && !cm_taken && !cm_heard && (dl = *(void **)((char *)v + 36))) {
      int pt[2] = {m->x, m->y};
      char *so = (char *)(uintptr_t)DisplayList_HitButton(dl, pt, 0),
           *ch = so ? *(char **)(so + SO_CHAR) : NULL;
      if (ch && *(int *)(ch + CH_TYPE) != 9 && !SObject_GetDisplayObject(so)) {
        void *o = NULL;
        while ((so = *(char **)(so + SO_PARENT)) && !(o = SObject_GetDisplayObject(so)))
          ;
        _Bool f = 0;
        if (o) {
          EventDispatcherObject_DispatchMouseEvent(o, cm_watch, 1, 1, m->x, m->y, NULL, 0, 0, &f, 0);
        } else {
          cm_seen = 1;
        }
      }
    }
    cm_watch = NULL;
    if (cm_seen && (dl = *(void **)((char *)v + 36))) {
      int pt[2] = {m->x, m->y};
      void *so = (void *)(uintptr_t)DisplayList_HitButton(dl, pt, 0), *re = field(so);
      if (re && focus(dl) == so) {
        if (had == so) {
          cm_edit = reflashed_edit_items(re);
        } else {
          cm_seen = 0;
        }
      }
      if (cm_seen) {
        reflashed_ctxmenu_open(cp, dl, m->x, m->y, cm_target);
      }
    }
    break;
  }
  case 4: View_RightMouseUp(v, m->x, m->y, clicks); break;
  case 5: View_MiddleMouseDown(v, m->x, m->y, clicks); break;
  case 6: View_MiddleMouseUp(v, m->x, m->y, clicks); break;
  case 7: wheel(v, m->x, m->y, m->buttons); break;
  case 8:
    View_CancelCapture(v, 1);
    lx = -99999999;
    break; /* the mouse has left the movie: Event.MOUSE_LEAVE, mouseOut */
  }
  update_cursor();
}

/* exported: type 0 move, 1 left down, 2 left up, 3/4 right down/up, 5/6 middle down/up, 7 wheel (buttons =
   delta in lines, up positive), 8 the mouse has left; otherwise buttons = held buttons (bit 0 left), and for
   a press or release its click count << 8 (2 double, 3 triple click) */
int reflashed_mouse(int type, int x, int y, int buttons) {
  struct mouse m = {type, x, y, buttons};
  return reflashed_enter(do_mouse, &m);
}

/* ---- after the player's element changed size (apple/UIKit.m fw_resize): redraw the whole stage, as Flash
   Player does on a resize, so a still movie shows at the new size without waiting for something on it to
   change */
void DisplayList_Invalidate(void *dl);

static void do_invalidate(void *p) {
  (void)p;
  void *v = entered_view;
  void *dl = v ? *(void **)((char *)v + 36) : NULL; /* View's DisplayList (GCMember, armv7 layout) */
  if (dl) {
    DisplayList_Invalidate(dl);
  }
}

int reflashed_invalidate(void) {
  return reflashed_enter(do_invalidate, NULL);
}

/* ---- the context menu's built-in commands (Flash Player's Zoom In/Out, Show All, Quality, Play, Loop,
   Rewind, Forward, Back): PlayerDebugger's handlers do the work (it sits inside CorePlayer at +68, armv7
   layout) */
void PlayerDebugger_OnZoomIn(void *);
void PlayerDebugger_OnZoomOut(void *);
void PlayerDebugger_OnZoom100(void *);
void DisplayList_Home(void *);
void PlayerDebugger_OnTogglePlay(void *);
void PlayerDebugger_OnToggleLoop(void *);
void PlayerDebugger_OnRewind(void *);
void CorePlayer_SetQualityStr(void *cp, const char *q);
void CorePlayer_GotoFrame(void *cp, int f);
int reflashed_ctxmenu_select_item(int index);
int reflashed_storage_usage(char *cp, int check);
#define CP_PD 68
#define CP_SPLAYER 428 /* ScriptPlayer* (its ScriptThread at offset 0) */
#define ST_FLAGS 40 /* ScriptThread: bit 0 loop, bit 1 playing */
static int cmd_code, cmd_res;
static const char *cmd_arg;
void reflashed_fullscreen(void *view, int arg); /* fullscreen.c */

static void do_cmd(void *p) {
  (void)p;
  void *v = entered_view;
  if (!v) {
    return;
  }
  char *cp = *(char **)((char *)v + 32), *pd = cp + CP_PD;
  char *st = *(char **)(cp + CP_SPLAYER), *dl = *(char **)((char *)v + 36);
  static int at100; /* with salign 100% is a camera rectangle too, as a zoom is */
  if (cmd_code >= 1 && cmd_code <= 3) {
    at100 = cmd_code == 3;
  } else if (cmd_code == 14) {
    at100 = 0;
  }
  cmd_res = 1;
  switch (cmd_code) {
  case 1: PlayerDebugger_OnZoomIn(pd); break;
  case 2: PlayerDebugger_OnZoomOut(pd); break;
  case 3: PlayerDebugger_OnZoom100(pd); break;
  case 14: DisplayList_Home(dl); break;
  case 4: PlayerDebugger_OnTogglePlay(pd); break;
  case 5: PlayerDebugger_OnToggleLoop(pd); break;
  case 6: PlayerDebugger_OnRewind(pd); break;
  case 7:
    if (cmd_arg) {
      CorePlayer_SetQualityStr(cp, cmd_arg);
    }
    break;
  case 8:
  case 9:
    if (st) {
      int f = *(int *)(st + 76) + (cmd_code == 8 ? 1 : -1);
      if (f >= 0) {
        CorePlayer_GotoFrame(cp, f);
      }
    }
    break;
  case 10: cmd_res = reflashed_ctxmenu_select_item((int)(uintptr_t)cmd_arg); break;
  case 12: {
    void *re = field(focus(*(void **)((char *)v + 36)));
    if (re) {
      reflashed_edit_do(re, (int)(uintptr_t)cmd_arg);
    }
    break;
  }
  case 13: cmd_res = reflashed_storage_usage(cp, (int)(uintptr_t)cmd_arg); break;
  case 15: reflashed_fullscreen(v, (int)(uintptr_t)cmd_arg); break;
  case 11:
    cmd_res = st ? *(unsigned short *)(st + ST_FLAGS) : 0;
    if (dl) {
      int cam = *(int *)(dl + 804) != 134217727;
      cmd_res |= (cam && !at100) << 16 | (cam ? at100 : (*(int *)(dl + 788) & 15) == 3) << 17;
    } /* camera, scale mode (3 noScale) */
    break;
  default:
    if (cmd_code >= 100 && cmd_code < 140 && st) {
      cmd_res = *(int *)(st + (cmd_code - 100) * 4);
    }
    break;
  }
}

/* cmd 1 zoom in, 2 zoom out, 3 100% (natural size), 14 show all, 4 play/stop, 5 loop, 6 rewind, 7 quality
   (arg "low"/"medium"/"high"/"best"), 8 forward, 9 back, 10 run custom item (arg index), 12 Edit menu item
   (arg 0 Cut 1 Copy 2 Paste 3 Delete 4 Select All), 13 the site's storage in use (arg 1: its limit changed),
   15 full screen (arg 0 the page left it, 2 its keyboard was allowed), 11 -> state bits (bit 0 loop, bit 1
   playing, bit 16 zoomed in, bit 17 at 100%) */
int reflashed_player_cmd(int cmd, const char *arg) {
  cmd_code = cmd;
  cmd_arg = arg;
  cmd_res = 0;
  reflashed_enter(do_cmd, NULL);
  return cmd_res;
}

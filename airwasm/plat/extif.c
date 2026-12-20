/* ExternalInterface for the AIR player in the browser. AIR for iOS compiles the platform side out
 * (ExternalInterface::available is false, CTPlayer::CallOut/EvalJS/AddCallback are empty); tools/air/irpatch.txt
 * renames those definitions so these take their place. The XML in both directions is Flash's own
 * (<invoke name=...><arguments>...</arguments></invoke>, results as <string>, <number>, <object>, ...); the host
 * (airhost.js) turns it into page JavaScript calls and back.
 *
 * Page -> ActionScript: air_ei_callin(xml) enters the player (tools/air/keyevent.py mode 4) and hands the request to
 * ExternalInterfaceGlobalData::CallIn, which finds the callback that addCallback registered. */
#include <stddef.h>
#include <stdint.h>
size_t strlen(const char *);

int host_ei_callout(const char *xml, int n);     /* -> length of the result XML, kept by the host */
int host_ei_eval(const char *js, int n);         /* -> length of the result string */
void host_ei_result(char *buf, int n);           /* copies the last result */
void host_ei_add_callback(const char *name, int n);

void *_ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(size_t, int);

static char *take_result(int n) {   /* the caller frees it with MMgc::SystemDelete */
    if (n < 0) return NULL;
    char *b = _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE((size_t)n + 1, 0);
    if (!b) return NULL;
    host_ei_result(b, n); b[n] = 0;
    return b;
}

_Bool _ZN17ExternalInterface9availableEP10CorePlayer(void *player) { (void)player; return 1; }
char *_ZN8CTPlayer7CallOutEPKc(void *self, const char *xml) { (void)self; return xml ? take_result(host_ei_callout(xml, (int)strlen(xml))) : NULL; }
char *_ZN8CTPlayer6EvalJSEPKc(void *self, const char *js) { (void)self; return js ? take_result(host_ei_eval(js, (int)strlen(js))) : NULL; }
void _ZN8CTPlayer11AddCallbackEPKc(void *self, const char *name) { (void)self; if (name) host_ei_add_callback(name, (int)strlen(name)); }

/* ---- running code inside the player (see keyevent.py) */
void air_key_event(void *player, void *arg, int mode);
void *_ZN7runtime10AIRRuntime10getRuntimeEv(void);
static void (*entered_fn)(void *);
static void *entered_view;   /* the stage's coreplayer::View, while a call runs entered */
_Bool air_entered_cb(void *view, void *arg, void *unused) { (void)unused; entered_view = view; if (entered_fn) entered_fn(arg); return 0; }
static int air_enter(void (*fn)(void *), void *arg) {
    char *rt = _ZN7runtime10AIRRuntime10getRuntimeEv();
    void *player = rt ? *(void **)(rt + 52) : NULL;   /* AIRRuntime's CTPlayer (CorePlayer at offset 0) */
    if (!player) return 0;
    void (*prev)(void *) = entered_fn;
    entered_fn = fn; air_key_event(player, arg, 4); entered_fn = prev;
    return 1;
}

void *_ZN10CorePlayer30GetExternalInterfaceGlobalDataEv(void *core);
char *_ZN27ExternalInterfaceGlobalDataCallIn(void *gd, char *xml, void *args)
    __asm__("_ZN27ExternalInterfaceGlobalData6CallInEPcN4MMgc5GCAPI5GCRefIN7avmplus11ArrayObjectEEE");
struct callin { char *xml; char *result; };
static void do_callin(void *p) {
    struct callin *c = p;
    char *rt = _ZN7runtime10AIRRuntime10getRuntimeEv();
    void *core = *(void **)(rt + 52);
    void *gd = _ZN10CorePlayer30GetExternalInterfaceGlobalDataEv(core);
    c->result = gd ? _ZN27ExternalInterfaceGlobalDataCallIn(gd, c->xml, NULL) : NULL;
}
/* exported: the request XML in wasm memory -> the result XML (owned by the player; NULL when nothing answered) */
char *air_ei_callin(char *xml) {
    struct callin c = { xml, NULL };
    return air_enter(do_callin, &c) ? c.result : NULL;
}

/* ExternalInterface.objectID: the id of the element the player sits in (the caller keeps no copy) */
int host_ei_object_id(char *buf, int n);
char *_ZN17ExternalInterface13get__objectIDEP10CorePlayerb(void *player, _Bool b) {
    static char id[256]; (void)player; (void)b;
    return host_ei_object_id(id, sizeof id) > 0 ? id : NULL;
}

/* ---- mouse input: the desktop player's coreplayer::View entry points, which AIR keeps (its iOS touch code calls
   them through CTPlayer::PostMouseEvent for the left button). x, y are view pixels (the canvas's drawing buffer). */
_Bool _ZN10coreplayer4View9MouseMoveEiibb(void *view, int x, int y, _Bool down, _Bool b);
_Bool _ZN10coreplayer4View9MouseDownEiii(void *view, int x, int y, int n);
_Bool _ZN10coreplayer4View7MouseUpEiii(void *view, int x, int y, int n);
_Bool _ZN10coreplayer4View14RightMouseDownEiii(void *view, int x, int y, int n);
_Bool _ZN10coreplayer4View12RightMouseUpEiii(void *view, int x, int y, int n);
_Bool _ZN10coreplayer4View15MiddleMouseDownEiii(void *view, int x, int y, int n);
_Bool _ZN10coreplayer4View13MiddleMouseUpEiii(void *view, int x, int y, int n);
/* the cursor for what is under the mouse now (hand over buttons and links, I-beam over text): AIR for iOS never asks,
   having no cursor, so it is worked out after every mouse event (plat/cursor.c shows it) */
int _ZN10coreplayer4View15CalculateCursorEv(void *view);
void host_cursor(int type);
static int last_cursor = -1;
static void update_cursor(void) {
    void *v = entered_view; if (!v) return;
    int c = _ZN10coreplayer4View15CalculateCursorEv(v);
    if (c != last_cursor) { last_cursor = c; host_cursor(c); }
}
struct mouse { int type, x, y, buttons; };
int _ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE(void *core, int c);
_Bool air_orig_DispatchMouseEvent(void *o, void *type, _Bool b, _Bool c, double x, double y, void *rel, int d, int e, _Bool *f, _Bool g);
static void *cm_watch; static int cm_seen;
_Bool _ZN7avmplus21EventDispatcherObject18DispatchMouseEventEPNS_6StringEbbddN4MMgc5GCAPI5GCRefINS_17InteractiveObjectEEEiiPbb(
    void *o, void *type, _Bool b, _Bool c, double x, double y, void *rel, int d, int e, _Bool *f, _Bool g) {
    if (cm_watch && type == cm_watch) cm_seen = 1;
    return air_orig_DispatchMouseEvent(o, type, b, c, x, y, rel, d, e, f, g);
}
/* after a right button press: 1 if Flash Player would open its context menu (see air_ctxmenu_items for the movie's) */
int air_ctxmenu_wanted(void) { return cm_seen; }
static void do_mouse(void *p) {
    struct mouse *m = p; void *v = entered_view; 
    if (!v) return;
    switch (m->type) {
    case 0: _ZN10coreplayer4View9MouseMoveEiibb(v, m->x, m->y, (m->buttons & 1) != 0, 0); break;
    case 1: _ZN10coreplayer4View9MouseMoveEiibb(v, m->x, m->y, 1, 0); _ZN10coreplayer4View9MouseDownEiii(v, m->x, m->y, 1); break;
    case 2: _ZN10coreplayer4View7MouseUpEiii(v, m->x, m->y, 1); break;
    case 3: {   /* note whether the click sends MouseEvent.CONTEXT_MENU (AIR skips it when the movie listens for rightMouseDown) */
        void *cp = *(void **)((char *)v + 32);
        cm_watch = (void *)(uintptr_t)_ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE(*(void **)((char *)cp + 60), 54);
        cm_seen = 0;
        _ZN10coreplayer4View14RightMouseDownEiii(v, m->x, m->y, 1);
        cm_watch = NULL;
        break; }
    case 4: _ZN10coreplayer4View12RightMouseUpEiii(v, m->x, m->y, 1); break;
    case 5: _ZN10coreplayer4View15MiddleMouseDownEiii(v, m->x, m->y, 1); break;
    case 6: _ZN10coreplayer4View13MiddleMouseUpEiii(v, m->x, m->y, 1); break;
    }
    update_cursor();
}
/* exported: type 0 move, 1 left down, 2 left up, 3/4 right down/up, 5/6 middle down/up; buttons = held buttons (bit 0 left) */
int air_mouse(int type, int x, int y, int buttons) {
    struct mouse m = { type, x, y, buttons };
    return air_enter(do_mouse, &m);
}

/* ---- after the player's element changed size (objc/fw/UIKit.m fw_resize): redraw the whole stage, as Flash Player
   does on a resize, so a still movie shows at the new size without waiting for something on it to change */
void _ZN11DisplayList10InvalidateEv(void *dl);
static void do_invalidate(void *p) {
    (void)p; void *v = entered_view;
    void *dl = v ? *(void **)((char *)v + 36) : NULL;   /* View's DisplayList (GCMember, armv7 layout) */
    if (dl) _ZN11DisplayList10InvalidateEv(dl);
}
int air_invalidate(void) { return air_enter(do_invalidate, NULL); }

/* ---- the context menu's built-in commands (Flash Player's Zoom In/Out, Show All, Quality, Play, Loop, Rewind,
   Forward, Back): PlayerDebugger's handlers do the work (it sits inside CorePlayer at +68, armv7 layout) */
void _ZN14PlayerDebugger8OnZoomInEv(void *); void _ZN14PlayerDebugger9OnZoomOutEv(void *); void _ZN14PlayerDebugger9OnZoom100Ev(void *);
void _ZN14PlayerDebugger12OnTogglePlayEv(void *); void _ZN14PlayerDebugger12OnToggleLoopEv(void *); void _ZN14PlayerDebugger8OnRewindEv(void *);
void _ZN10CorePlayer13SetQualityStrEPKc(void *cp, const char *q);
void _ZN10CorePlayer9GotoFrameEi(void *cp, int f);
int air_ctxmenu_select_item(int index);
#define CP_PD 68
#define CP_SPLAYER 428        /* ScriptPlayer* (its ScriptThread at offset 0) */
#define ST_FLAGS 40           /* ScriptThread: bit 0 loop, bit 1 playing */
static int cmd_code, cmd_res; static const char *cmd_arg;
static void do_cmd(void *p) {
    (void)p; void *v = entered_view; if (!v) return;
    char *cp = *(char **)((char *)v + 32), *pd = cp + CP_PD;
    char *st = *(char **)(cp + CP_SPLAYER);
    cmd_res = 1;
    switch (cmd_code) {
    case 1: _ZN14PlayerDebugger8OnZoomInEv(pd); break;
    case 2: _ZN14PlayerDebugger9OnZoomOutEv(pd); break;
    case 3: _ZN14PlayerDebugger9OnZoom100Ev(pd); break;
    case 4: _ZN14PlayerDebugger12OnTogglePlayEv(pd); break;
    case 5: _ZN14PlayerDebugger12OnToggleLoopEv(pd); break;
    case 6: _ZN14PlayerDebugger8OnRewindEv(pd); break;
    case 7: if (cmd_arg) _ZN10CorePlayer13SetQualityStrEPKc(cp, cmd_arg); break;
    case 8: case 9: if (st) { int f = *(int *)(st + 76) + (cmd_code == 8 ? 1 : -1); if (f >= 0) _ZN10CorePlayer9GotoFrameEi(cp, f); } break;
    case 10: cmd_res = air_ctxmenu_select_item((int)(uintptr_t)cmd_arg); break;
    case 11: cmd_res = st ? *(unsigned short *)(st + ST_FLAGS) : 0; break;
    default: if (cmd_code >= 100 && cmd_code < 140 && st) cmd_res = *(int *)(st + (cmd_code - 100) * 4); break;
    }
}
/* cmd 1 zoom in, 2 zoom out, 3 show all, 4 play/stop, 5 loop, 6 rewind, 7 quality (arg "low"/"medium"/"high"/"best"),
   8 forward, 9 back, 10 run custom item (arg index), 11 -> state bits (bit 0 loop, bit 1 playing) */
int air_player_cmd(int cmd, const char *arg) {
    cmd_code = cmd; cmd_arg = arg; cmd_res = 0;
    air_enter(do_cmd, NULL);
    return cmd_res;
}

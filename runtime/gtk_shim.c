/* Headless GLib/GTK shims (first stage: allocation, lists, utf8; GUI calls are traced no-ops). */
#include <stdlib.h>
#include <string.h>
#include "rt.h"
#define ARG(n) LD32(esp + 4 + 4 * (n))
#define RV(v) do { eax = (u32)(unsigned long)(v); } while (0)
__attribute__((import_module("env"), import_name("host_log"))) void host_log(const char *s);
void rt_log_import(const char *n) {            /* log each distinct import once */
  static const char *seen[2048]; static int ns;
  for (int i = 0; i < ns; i++) if (seen[i] == n) return;
  if (ns < 2048) seen[ns++] = n;
  host_log(n);
}
void imp_g_malloc0(void) { RV(calloc(1, ARG(0))); }
void imp_g_free(void) { free((void *)(unsigned long)ARG(0)); }
void imp_g_strdup(void) { const char *s = (const char *)(unsigned long)ARG(0); RV(s ? strdup(s) : 0); }
void imp_g_strfreev(void) { u32 v = ARG(0); if (!v) return; for (u32 p = v; LD32(p); p += 4) free((void *)(unsigned long)LD32(p)); free((void *)(unsigned long)v); }
void imp_g_utf8_strlen(void) { const unsigned char *s = (const unsigned char *)(unsigned long)ARG(0); int max = (int)ARG(1), n = 0; for (; *s && (max < 0 || (int)(s - (const unsigned char *)(unsigned long)ARG(0)) < max); s++) if ((*s & 0xc0) != 0x80) n++; RV(n); }
void imp_g_utf8_validate(void) { RV(1); }
void imp_g_ascii_toupper(void) { u32 c = ARG(0); RV(c >= 'a' && c <= 'z' ? c - 32 : c); }
void imp_g_error_free(void) {}
/* GList / GSList: node = {data,next,(prev)} */
void imp_g_list_length(void) { int n = 0; for (u32 p = ARG(0); p; p = LD32(p + 4)) n++; RV(n); }
void imp_g_list_nth_data(void) { u32 p = ARG(0); for (u32 i = ARG(1); p && i; i--) p = LD32(p + 4); RV(p ? LD32(p) : 0); }
void imp_g_list_free(void) { u32 p = ARG(0); while (p) { u32 n = LD32(p + 4); free((void *)(unsigned long)p); p = n; } }
void imp_g_slist_append(void) {
  u32 head = ARG(0), data = ARG(1); u32 *n = calloc(1, 8); n[0] = data;
  if (!head) { RV(n); return; }
  u32 p = head; while (LD32(p + 4)) p = LD32(p + 4); ST32(p + 4, (u32)(unsigned long)n); RV(head);
}

/* ---- fake GObject-ish world: unique type ids, zeroed objects, one screen/monitor ---- */
u32 rt_type_id(const char *n) { static const char *seen[1024]; static int ns;
  for (int i = 0; i < ns; i++) if (seen[i] == n) return 0x1000 + 4 * i;
  if (ns < 1024) seen[ns++] = n; return 0x1000 + 4 * (ns - 1); }
static u32 gdkwin_singleton;
u32 rt_obj(void) {
  u8 *o = calloc(1, 1024);
  /* GtkObject flags: REALIZED|MAPPED|VISIBLE|SENSITIVE|PARENT_SENSITIVE; widget allocation 320x240 */
  ST32((u32)(unsigned long)o + 0xC, 0x7C0); ST32((u32)(unsigned long)o + 0x2c, 320); ST32((u32)(unsigned long)o + 0x30, 240);
  if (!gdkwin_singleton) { u8 *w = calloc(1, 1024); gdkwin_singleton = (u32)(unsigned long)w; }
  ST32((u32)(unsigned long)o + 0x34, gdkwin_singleton);
  return (u32)(unsigned long)o;
}
static u32 singleton(u32 *slot) { if (!*slot) *slot = rt_obj(); return *slot; }
static u32 g_screen, g_display, g_root;
void imp_gdk_screen_get_default(void) { rt_log_import("gdk_screen_get_default"); RV(singleton(&g_screen)); }
void imp_gdk_display_get_default(void) { rt_log_import("gdk_display_get_default"); RV(singleton(&g_display)); }
void imp_gdk_display_get_default_screen(void) { rt_log_import("gdk_display_get_default_screen"); RV(singleton(&g_screen)); }
void imp_gtk_widget_get_screen(void) { rt_log_import("gtk_widget_get_screen"); RV(singleton(&g_screen)); }
void imp_gdk_get_default_root_window(void) { rt_log_import("gdk_get_default_root_window"); RV(singleton(&g_root)); }
void imp_gdk_screen_get_width(void) { RV(1280); }
void imp_gdk_screen_get_height(void) { RV(720); }
void imp_gdk_screen_get_n_monitors(void) { RV(1); }
void imp_gdk_screen_get_monitor_at_window(void) { RV(0); }
void imp_gdk_screen_get_monitor_geometry(void) { u32 r = ARG(2); if (r) { ST32(r, 0); ST32(r + 4, 0); ST32(r + 8, 1280); ST32(r + 12, 720); } }
void imp_gdk_x11_drawable_get_xid(void) { RV(0x400001); }
void imp_gdk_x11_drawable_get_xdisplay(void) { RV(0x300000); }

/* ---- minimal GLib/GTK main loop: signal table, timeouts/idles, synthetic events ---- */
#include <time.h>
#include <stdio.h>
static void callN(u32 fn, int n, const u32 *a) {
  for (int i = n - 1; i >= 0; i--) { esp -= 4; ST32(esp, a[i]); }
  esp -= 4; ST32(esp, 0);
  call_ind(fn); esp += 4 * n;
}
typedef struct { char name[32]; u32 inst, fn, data; } Conn;
static Conn conns[256]; static int nconn;
static u32 filt_fn[8], filt_data[8]; static int nfilt;
static int quit_flag; void rt_run_threads(void);
typedef struct { u32 fn, data, ms; double next; int idle, id; } Src;
static Src srcs[64]; static int nsrc, next_id = 1;
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }

void imp_g_signal_connect_data(void) {
  const char *nm = (const char *)(unsigned long)ARG(1);
  if (nconn < 256) { Conn *c = &conns[nconn++]; strncpy(c->name, nm, 31); c->name[31] = 0; c->inst = ARG(0); c->fn = ARG(2); c->data = ARG(3); }
  char b[96]; snprintf(b, sizeof b, "signal %s fn=%x data=%x", nm, ARG(2), ARG(3)); host_log(b);
  RV(nconn);
}
void imp_gdk_window_add_filter(void) { if (nfilt < 8) { filt_fn[nfilt] = ARG(1); filt_data[nfilt++] = ARG(2); } }
static int add_src(u32 ms, u32 fn, u32 data, int idle) {
  if (nsrc >= 64) return 0; Src *s = &srcs[nsrc++]; s->fn = fn; s->data = data; s->ms = ms; s->idle = idle; s->next = now_ms() + ms; s->id = next_id++;
  char b[64]; snprintf(b, sizeof b, "source %s ms=%u fn=%x", idle ? "idle" : "timeout", ms, fn); host_log(b);
  return s->id;
}
void imp_g_timeout_add(void) { RV(add_src(ARG(0), ARG(1), ARG(2), 0)); }
void imp_gdk_threads_add_timeout(void) { RV(add_src(ARG(0), ARG(1), ARG(2), 0)); }
void imp_g_idle_add(void) { RV(add_src(0, ARG(0), ARG(1), 1)); }
void imp_gdk_threads_add_idle(void) { RV(add_src(0, ARG(0), ARG(1), 1)); }
void imp_g_source_remove(void) { u32 id = ARG(0); for (int i = 0; i < nsrc; i++) if (srcs[i].id == (int)id) { srcs[i] = srcs[--nsrc]; RV(1); return; } RV(0); }
void imp_gtk_main_quit(void) { host_log("gtk_main_quit called"); quit_flag = 1; }
void imp_gtk_main_iteration(void) { RV(0); }
void imp_gtk_events_pending(void) { RV(0); }

static void fire(const char *name, u32 evtype) {
  u32 ev = rt_obj(); if (evtype == 0xfffffffeu) { ST32(ev + 8, 320); ST32(ev + 12, 240); evtype = 0; } else ST32(ev, evtype);
  if (evtype == 32) ST32(ev + 20, 0); /* new_window_state: MAXIMIZED? keep 0 */
  u32 main_data = nconn ? conns[0].data : 0;
  for (int i = 0; i < nconn; i++) if (!strcmp(conns[i].name, name) && conns[i].data == main_data) {
    int ev_sig = evtype != 0xffffffffu;
    u32 a[3] = { conns[i].inst, ev_sig ? ev : conns[i].data, conns[i].data };
    callN(conns[i].fn, ev_sig ? 3 : 2, a);
    char b[64]; snprintf(b, sizeof b, "fired %s -> %u", name, eax); host_log(b);
  }
}
int rt_np_timers(void);
static void poll_async(void);
/* one event-loop iteration: threads, glib sources, NPAPI timers */
double rt_gtk_next(void) { double b = 1e18; for (int i = 0; i < nsrc; i++) if (srcs[i].next < b) b = srcs[i].next; return b; }
int rt_pump(void) {
  int n = 0; rt_run_threads(); double t = now_ms();
  for (int i = 0; i < nsrc; i++) if (srcs[i].next <= t) {
    u32 a[1] = { srcs[i].data }; u32 fn = srcs[i].fn; int id = srcs[i].id; callN(fn, 1, a); n++;
    int keep = eax & 0xff;
    for (int j = 0; j < nsrc; j++) if (srcs[j].id == id) { if (keep) srcs[j].next = now_ms() + srcs[j].ms; else srcs[j] = srcs[--nsrc]; break; }
  }
  poll_async();
  return n + rt_np_timers();
}
void imp_gtk_main(void) {
  host_log("gtk_main enter");
  { static const int xt[] = {19, 22, 12, 9}; for (int k = 0; k < 4; k++) for (int f = 0; f < nfilt; f++) { u32 xe = rt_obj(); ST32(xe, xt[k]); ST32(xe + 12, 0x300000); ST32(xe + 16, 0x400001); u32 ge = rt_obj(); u32 a[3] = { xe, ge, filt_data[f] }; callN(filt_fn[f], 3, a); char b[64]; snprintf(b, 64, "filter %x type %d -> %u", filt_fn[f], xt[k], eax); host_log(b); } } fire("realize", 0xffffffffu); fire("map", 0xffffffffu); fire("show", 0xffffffffu);
  fire("size-allocate", 0xfffffffeu);
  fire("configure-event", 13); fire("window-state-event", 32); fire("map-event", 14); fire("focus-in-event", 10); fire("focus_in_event", 10); fire("expose-event", 2); fire("expose_event", 2);
  double t0 = now_ms();
  while (!quit_flag && now_ms() - t0 < 30000) {
    rt_run_threads();
    double t = now_ms();
    for (int i = 0; i < nsrc && !quit_flag; i++) if (srcs[i].next <= t) {
      host_log("run source"); u32 a[1] = { srcs[i].data }; u32 fn = srcs[i].fn; int id = srcs[i].id; callN(fn, 1, a);
      int keep = eax & 0xff;
      for (int j = 0; j < nsrc; j++) if (srcs[j].id == id) { if (keep) srcs[j].next = now_ms() + srcs[j].ms; else srcs[j] = srcs[--nsrc]; break; }
    }
  }
  { char b[64]; snprintf(b,64,"gtk_main leave quit=%d t=%.0f", quit_flag, now_ms()-t0); host_log(b); }
}

/* ---- minimal GObject: registered types get real class/instance memory and run their init callbacks ---- */
typedef struct { u32 parent, class_size, class_init, class_data, inst_size, inst_init, klass; char name[40]; } GType_;
static GType_ gtypes[64]; static int ngt;
#define GT_BASE 0x2000u
void imp_g_type_register_static(void) {
  if (ngt >= 64) { RV(0); return; }
  GType_ *t = &gtypes[ngt]; u32 info = ARG(2);
  t->parent = ARG(0); strncpy(t->name, (const char *)(unsigned long)ARG(1), 39);
  t->class_size = LD32(info) & 0xffff; t->class_init = LD32(info + 12); t->class_data = LD32(info + 20);
  t->inst_size = LD32(info + 24) & 0xffff; t->inst_init = LD32(info + 28);
  char b[128]; snprintf(b, sizeof b, "type_register %s parent=%x csz=%x isz=%x cinit=%x iinit=%x", t->name, t->parent, t->class_size, t->inst_size, t->class_init, t->inst_init); host_log(b);
  RV(GT_BASE + 16 * ngt++);
}
static GType_ *gt_of(u32 ty) { return (ty >= GT_BASE && ty < GT_BASE + 16 * 64 && ((ty - GT_BASE) / 16) < (u32)ngt) ? &gtypes[(ty - GT_BASE) / 16] : 0; }
static u32 gt_class(GType_ *t) {
  if (t->klass) return t->klass;
  t->klass = (u32)(unsigned long)calloc(1, t->class_size ? t->class_size : 256);
  GType_ *p = gt_of(t->parent); if (p) { u32 pk = gt_class(p); memcpy((void *)(unsigned long)t->klass, (void *)(unsigned long)pk, p->class_size < t->class_size ? p->class_size : t->class_size); }
  ST32(t->klass, t->klass);
  if (t->class_init) { u32 a[2] = { t->klass, t->class_data }; callN(t->class_init, 2, a); }
  char b[400]; int n = snprintf(b, sizeof b, "class %s slots:", t->name);
  for (u32 o = 0; o < t->class_size && n < 380; o += 4) { u32 v = LD32(t->klass + o); if (v >= 0x8000000u && v < 0x8f6b338u) n += snprintf(b + n, sizeof b - n, " %x=%x", o, v); }
  host_log(b);
  return t->klass;
}
static void gt_init_inst(GType_ *t, u32 inst) {
  GType_ *p = gt_of(t->parent); if (p) gt_init_inst(p, inst);
  if (t->inst_init) { u32 a[2] = { inst, gt_class(t) }; callN(t->inst_init, 2, a); }
}
void imp_g_object_new(void) {
  GType_ *t = gt_of(ARG(0));
  if (!t) { RV(rt_obj()); return; }
  u32 isz = t->inst_size ? t->inst_size : 256;
  u32 inst = (u32)(unsigned long)calloc(1, isz < 512 ? 512 : isz);
  ST32(inst, gt_class(t)); ST32(inst + 4, 1);
  gt_init_inst(t, inst);
  char b[96]; snprintf(b, sizeof b, "g_object_new %s -> %x", t->name, inst); host_log(b);
  RV(inst);
}

/* ---- signals: g_signal_new registers a name; emit calls matching handlers connected via g_signal_connect_data ---- */
static char signames[64][40]; static int nsigs;
void imp_g_signal_new(void) {
  if (nsigs >= 64) { RV(0); return; }
  strncpy(signames[nsigs], (const char *)(unsigned long)ARG(0), 39);
  char b[96]; snprintf(b, sizeof b, "g_signal_new %s -> %d", signames[nsigs], nsigs + 1); host_log(b);
  RV(++nsigs);
}
static void emit_named(u32 inst, const char *name, int nextra, u32 extra0) {
  for (int i = 0; i < nconn; i++) if (conns[i].inst == inst && !strcmp(conns[i].name, name)) {
    u32 a[4]; int n = 0; a[n++] = inst; if (nextra) a[n++] = extra0; a[n++] = conns[i].data;
    callN(conns[i].fn, n, a);
  }
}
void imp_g_signal_emit_by_name(void) { emit_named(ARG(0), (const char *)(unsigned long)ARG(1), 0, 0); }
void imp_g_signal_emit(void) { u32 id = ARG(1); if (id >= 1 && id <= (u32)nsigs) emit_named(ARG(0), signames[id - 1], 0, 0); }

/* ---- GHashTable (linear table; equality via the user's function, direct compare when none) ---- */
typedef struct { u32 hashf, eqf, kd, vd; int n, cap; u32 *k, *v; } HT;
void imp_g_direct_hash(void) { RV(ARG(0)); }
void imp_g_direct_equal(void) { RV(ARG(0) == ARG(1)); }
void imp_g_str_equal(void) { RV(!strcmp((const char *)(unsigned long)ARG(0), (const char *)(unsigned long)ARG(1))); }
void imp_g_str_hash(void) { u32 h = 5381; for (const unsigned char *s = (const unsigned char *)(unsigned long)ARG(0); *s; s++) h = h * 33 + *s; RV(h); }
void imp_g_int_hash(void) { RV(LD32(ARG(0))); }
void imp_g_int_equal(void) { RV(LD32(ARG(0)) == LD32(ARG(1))); }
static HT *ht_of(u32 h) { return (HT *)(unsigned long)h; }
static int ht_eq(HT *t, u32 a, u32 b) {
  if (a == b) return 1; if (!t->eqf) return 0;
  u32 args[2] = { a, b }; callN(t->eqf, 2, args); return (eax & 0xff) != 0;
}
static int ht_find(HT *t, u32 key) { for (int i = 0; i < t->n; i++) if (ht_eq(t, t->k[i], key)) return i; return -1; }
static u32 ht_new(u32 hf, u32 ef, u32 kd, u32 vd) { HT *t = calloc(1, sizeof *t); t->hashf = hf; t->eqf = ef; t->kd = kd; t->vd = vd; return (u32)(unsigned long)t; }
void imp_g_hash_table_new(void) { RV(ht_new(ARG(0), ARG(1), 0, 0)); }
void imp_g_hash_table_new_full(void) { RV(ht_new(ARG(0), ARG(1), ARG(2), ARG(3))); }
static void ht_put(u32 h, u32 k, u32 v) {
  HT *t = ht_of(h); if (!t) return; int i = ht_find(t, k);
  if (i >= 0) { t->v[i] = v; return; }
  if (t->n == t->cap) { t->cap = t->cap ? t->cap * 2 : 16; t->k = realloc(t->k, 4 * t->cap); t->v = realloc(t->v, 4 * t->cap); }
  t->k[t->n] = k; t->v[t->n++] = v;
}
void imp_g_hash_table_insert(void) { ht_put(ARG(0), ARG(1), ARG(2)); RV(1); }
void imp_g_hash_table_replace(void) { ht_put(ARG(0), ARG(1), ARG(2)); RV(1); }
void imp_g_hash_table_lookup(void) { HT *t = ht_of(ARG(0)); int i = t ? ht_find(t, ARG(1)) : -1; RV(i >= 0 ? t->v[i] : 0); }
void imp_g_hash_table_lookup_extended(void) { HT *t = ht_of(ARG(0)); int i = t ? ht_find(t, ARG(1)) : -1;
  if (i >= 0) { if (ARG(2)) ST32(ARG(2), t->k[i]); if (ARG(3)) ST32(ARG(3), t->v[i]); } RV(i >= 0); }
void imp_g_hash_table_contains(void) { HT *t = ht_of(ARG(0)); RV(t && ht_find(t, ARG(1)) >= 0); }
void imp_g_hash_table_size(void) { HT *t = ht_of(ARG(0)); RV(t ? t->n : 0); }
static int ht_del(u32 h, u32 key, int call_destroy) {
  HT *t = ht_of(h); int i = t ? ht_find(t, key) : -1; if (i < 0) return 0;
  u32 k = t->k[i], v = t->v[i]; t->k[i] = t->k[t->n - 1]; t->v[i] = t->v[t->n - 1]; t->n--;
  if (call_destroy) { if (t->kd) { u32 a[1] = { k }; callN(t->kd, 1, a); } if (t->vd) { u32 a[1] = { v }; callN(t->vd, 1, a); } }
  return 1;
}
void imp_g_hash_table_remove(void) { RV(ht_del(ARG(0), ARG(1), 1)); }
void imp_g_hash_table_steal(void) { RV(ht_del(ARG(0), ARG(1), 0)); }
void imp_g_hash_table_destroy(void) { HT *t = ht_of(ARG(0)); if (!t) return; while (t->n) ht_del(ARG(0), t->k[t->n - 1], 1); }
void imp_g_hash_table_unref(void) { }
void imp_g_hash_table_remove_all(void) { HT *t = ht_of(ARG(0)); if (!t) return; while (t->n) ht_del(ARG(0), t->k[t->n - 1], 1); }
void imp_g_hash_table_foreach(void) { HT *t = ht_of(ARG(0)); u32 fn = ARG(1), data = ARG(2); if (!t) return;
  for (int i = 0; i < t->n; i++) { u32 a[3] = { t->k[i], t->v[i], data }; callN(fn, 3, a); } }

/* the player's cross-thread work queue is drained by its perform_async handler; with no real threads, poll it each pump */
static void poll_async(void) {
  for (int i = 0; i < nconn; i++) if (!strcmp(conns[i].name, "perform_async")) { u32 a[2] = { conns[i].inst, conns[i].data }; callN(conns[i].fn, 2, a); }
}

/* ---- minimal Xlib visual info (24-bit TrueColor) ---- */
void imp_XVisualIDFromVisual(void) { RV(0x21); }
void imp_XGetVisualInfo(void) {
  u32 vi = (u32)(unsigned long)calloc(1, 64);
  ST32(vi, ARG(0) ? 0x310000 : 0); ST32(vi + 4, 0x21); ST32(vi + 8, 0); ST32(vi + 12, 24); ST32(vi + 16, 4);
  ST32(vi + 20, 0xff0000); ST32(vi + 24, 0xff00); ST32(vi + 28, 0xff); ST32(vi + 32, 256); ST32(vi + 36, 8);
  if (ARG(3)) ST32(ARG(3), 1);
  RV(vi);
}

/* plugin (windowed XEmbed) mode: the browser's gtk loop would deliver these; we drive them from the host */
static void fire_event_sig(int type, int w, int h) {
  for (int i = 0; i < nconn; i++) if (!strcmp(conns[i].name, "event")) {
    u32 ev = rt_obj();
    ST32(ev, type); ST32(ev + 4, 0x300000);
    if (type == 13) { ST32(ev + 12, 0); ST32(ev + 16, 0); ST32(ev + 20, w); ST32(ev + 24, h); }
    if (type == 2) { ST32(ev + 12, 0); ST32(ev + 16, 0); ST32(ev + 20, w); ST32(ev + 24, h); ST32(ev + 32, 0); }
    u32 a[3] = { conns[i].inst, ev, conns[i].data };
    callN(conns[i].fn, 3, a);
    char b[64]; snprintf(b, sizeof b, "event sig type %d -> %u", type, eax); host_log(b);
  }
}
void rt_gtk_activate(int w, int h) {
  fire("realize", 0xffffffffu); fire("map", 0xffffffffu); fire("show", 0xffffffffu);
  fire_event_sig(14, w, h); fire_event_sig(13, w, h); fire_event_sig(10, w, h);
}
void rt_gtk_expose(int w, int h) { fire_event_sig(2, w, h); }
/* mouse/keyboard from the host as GdkEvent structs (GDK 2 layouts): kind 3 motion, 4/7 button press/release, 8/9 key press/release */
static void st_dbl(u32 a, double d) { u64 v; memcpy(&v, &d, 8); ST64(a, v); }
void rt_gtk_input(int kind, int x, int y, int arg, int state) {
  static u32 tm = 1000; tm += 16;
  for (int i = 0; i < nconn; i++) if (!strcmp(conns[i].name, "event")) {
    u32 ev = rt_obj();
    ST32(ev, kind); ST32(ev + 4, 0x300000); ST32(ev + 12, tm);
    if (kind == 4 || kind == 7) { st_dbl(ev + 16, x); st_dbl(ev + 24, y); ST32(ev + 36, state); ST32(ev + 40, arg); st_dbl(ev + 48, x); st_dbl(ev + 56, y); }
    else if (kind == 3) { st_dbl(ev + 16, x); st_dbl(ev + 24, y); ST32(ev + 36, state); st_dbl(ev + 48, x); st_dbl(ev + 56, y); }
    else { u32 kv = arg; if (arg == 13) kv = 0xff0d; else if (arg == 8) kv = 0xff08; else if (arg == 9) kv = 0xff09; else if (arg == 27) kv = 0xff1b;
           else if (arg >= 37 && arg <= 40) kv = 0xff51 + (arg - 37); ST32(ev + 16, state); ST32(ev + 20, kv); ST16(ev + 32, kv & 0xff); }
    u32 a[3] = { conns[i].inst, ev, conns[i].data };
    callN(conns[i].fn, 3, a);
    char b[64]; snprintf(b, sizeof b, "input %d -> %u", kind, eax); host_log(b);
  }
}

void imp_gtk_clipboard_get(void) { static u32 cb; if (!cb) cb = (u32)(unsigned long)calloc(1, 64); RV(cb); }

static u32 g_vis;
static u32 sysvis(void) { if (!g_vis) { u32 v = rt_obj(); ST32(v + 12, 4); ST32(v + 16, 24); ST32(v + 20, 0); ST32(v + 24, 256); ST32(v + 28, 8); ST32(v + 32, 0xff0000); ST32(v + 36, 16); ST32(v + 40, 8); ST32(v + 44, 0xff00); ST32(v + 48, 8); ST32(v + 52, 8); ST32(v + 56, 0xff); ST32(v + 60, 0); ST32(v + 64, 8); g_vis = v; } return g_vis; }
void imp_gdk_drawable_get_display(void) { rt_log_import("gdk_drawable_get_display"); RV(singleton(&g_display)); }
void imp_gdk_drawable_get_screen(void) { rt_log_import("gdk_drawable_get_screen"); RV(singleton(&g_screen)); }
void imp_gdk_visual_get_system(void) { RV(sysvis()); }
void imp_gdk_drawable_get_colormap(void) { static u32 cm; if (!cm) cm = rt_obj(); RV(cm); }

/* ---- X keyboard: the host sends real X keycodes (evdev + 8, US layout); map keycode -> keysym and back ---- */
static u32 xk_to_keysym(u32 k, int shift) {
  static const char r1[] = "1234567890-=", r1s[] = "!@#$%^&*()_+", r2[] = "qwertyuiop[]", r2s[] = "QWERTYUIOP{}", r3[] = "asdfghjkl;'`", r3s[] = "ASDFGHJKL:\"~", r4[] = "zxcvbnm,./", r4s[] = "ZXCVBNM<>?";
  if (k >= 10 && k <= 21) return (shift ? r1s : r1)[k - 10];
  if (k >= 24 && k <= 35) return (shift ? r2s : r2)[k - 24];
  if (k >= 38 && k <= 49) return (shift ? r3s : r3)[k - 38];
  if (k >= 52 && k <= 61) return (shift ? r4s : r4)[k - 52];
  if (k >= 67 && k <= 76) return 0xffbe + (k - 67);
  switch (k) {
    case 9: return 0xff1b; case 22: return 0xff08; case 23: return 0xff09; case 36: return 0xff0d; case 37: return 0xffe3; case 50: return 0xffe1; case 51: return shift ? '|' : '\\';
    case 62: return 0xffe2; case 64: return 0xffe9; case 65: return 32; case 95: return 0xffc8; case 96: return 0xffc9; case 110: return 0xff50; case 111: return 0xff52; case 112: return 0xff55;
    case 113: return 0xff51; case 114: return 0xff53; case 115: return 0xff57; case 116: return 0xff54; case 117: return 0xff56; case 118: return 0xff63; case 119: return 0xffff;
  }
  return 0;
}
#define js_to_keysym xk_to_keysym
void imp_XLookupString(void) {   /* int XLookupString(XKeyEvent*, char *buf, int n, KeySym *sym, XComposeStatus*) */
  u32 ev = ARG(0), buf = ARG(1), n = ARG(2), symp = ARG(3);
  u32 kc = LD32(ev + 52), st = LD32(ev + 48); u32 sym = js_to_keysym(kc, st & 1);
  if (symp) ST32(symp, sym);
  int len = 0; if (sym >= 32 && sym < 127 && n >= 1 && buf) { *(char *)(unsigned long)buf = (char)sym; len = 1; }
  else if (sym == 0xff0d && n >= 1 && buf) { *(char *)(unsigned long)buf = '\r'; len = 1; }
  else if (sym == 0xff08 && n >= 1 && buf) { *(char *)(unsigned long)buf = 8; len = 1; }
  else if (sym == 0xff09 && n >= 1 && buf) { *(char *)(unsigned long)buf = 9; len = 1; }
  else if (sym == 0xff1b && n >= 1 && buf) { *(char *)(unsigned long)buf = 27; len = 1; }
  eax = len;
}
void imp_XKeysymToKeycode(void) {  /* KeyCode XKeysymToKeycode(Display*, KeySym) */
  u32 s = ARG(1), r = 0;
  for (u32 k = 8; k < 256 && !r; k++) if (js_to_keysym(k, 0) == s || js_to_keysym(k, 1) == s) r = k;
  eax = r;
}
/* gdk_keyval_to_unicode(guint keyval): latin-1 keyvals map to themselves, 0x01000000+u to u (what native GDK returns for these) */
void imp_gdk_keyval_to_unicode(void) { u32 k = ARG(0); eax = (k >= 0x20 && k < 0x7f) || (k >= 0xa0 && k < 0x100) ? k : (k >= 0x1000100 && k < 0x1110000) ? k - 0x1000000 : 0; }
/* XQueryKeymap(Display*, char keys[32]): no physical keys are held in the (synthetic) event model */
void imp_XQueryKeymap(void) { u32 p = ARG(1); if (p) memset((void *)(unsigned long)p, 0, 32); eax = 1; }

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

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
u32 rt_obj(void) { return (u32)(unsigned long)calloc(1, 1024); }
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

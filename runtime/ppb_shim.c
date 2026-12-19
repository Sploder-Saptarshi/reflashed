/* PPAPI "browser" side for libpepflashplayer.so: PPB_GetInterface + PPB_* function tables.
   Slot names come from the real Pepper headers (tools/gen_ppb.py -> ppb_names.h). Each (interface, slot) gets a fake address
   (PPB_BASE + (iface*NSLOT+slot)*16); calls reach rt_ppb_call(), which runs a handler from the registry below, or logs and returns 0.
   Resources/vars live in small tables here; completion callbacks are queued and run by rt_ppb_pump() from the host event loop. */
#include <strings.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include "rt.h"
#include "ppb_names.h"
#define ARG(n) LD32(esp + 4 + 4 * (n))
__attribute__((import_module("env"), import_name("host_log"))) void host_log(const char *s);
__attribute__((import_module("env"), import_name("host_present"))) void host_present(const unsigned *fb, int w, int h);
__attribute__((import_module("env"), import_name("host_audio_write"))) void host_audio_write(const void *buf, int frames, int rate, int channels, int bytes);
__attribute__((import_module("env"), import_name("host_fetch"))) int host_fetch(const char *url, u32 *out);   /* browser: fetch(url) -> malloc'd body in out[0], length out[1]; returns length, -status on HTTP error, -1 failure, -2 = no host support (use files) */
__attribute__((import_module("env"), import_name("host_font"))) int host_font(int op, const char *css, const char *text, u32 a, u32 b);
__attribute__((import_module("env"), import_name("host_gl"))) u32 host_gl(const char *name, u32 argp);
#define PPB_BASE 0xf4000000u
#define PPB_NSLOT 160
#define PPB_MAXIF 160
static char *ifname[PPB_MAXIF]; static const struct ppb_iface *ifdef_[PPB_MAXIF]; static int nif;
typedef int (*ppb_h)(u32 esp);        /* args via ARG(n); set eax; return 1 if the callee also pops a hidden struct-return pointer */
static ppb_h handlers[PPB_MAXIF][PPB_NSLOT];
static const char *slotname[PPB_MAXIF][PPB_NSLOT];
static int logall, trace_all;
void rt_ppb_trace(int on) { trace_all = on; }
static void lg(const char *f, ...) { char b[256]; __builtin_va_list ap; __builtin_va_start(ap, f); vsnprintf(b, sizeof b, f, ap); __builtin_va_end(ap); host_log(b); }

/* ---- vars (strings only are refcounted objects) ---- */
enum { V_UNDEF, V_NULL, V_BOOL, V_INT, V_DOUBLE, V_STRING };
static struct { char *s; u32 len; int rc; } vars[256]; static int nvars = 1;
static void ret_var(u32 sret, u32 type, u32 val) { ST32(sret, type); ST32(sret + 4, 0); ST32(sret + 8, val); ST32(sret + 12, 0); eax = sret; }
static u32 new_str(const char *s, u32 len) { int i = nvars++ % 256; if (!i) i = nvars++ % 256; free(vars[i].s); vars[i].s = malloc(len + 1); memcpy(vars[i].s, s, len); vars[i].s[len] = 0; vars[i].len = len; vars[i].rc = 1; return i; }
static void ret_str(u32 sret, const char *s) { ret_var(sret, V_STRING, new_str(s, strlen(s))); }

/* ---- resources ---- */
enum { R_NONE, R_LOOP, R_REQ, R_LOADER, R_RESP, R_G2D, R_IMG, R_G3D, R_VIEW, R_INPUT, R_ACFG, R_AUDIO, R_FONT };
struct res { int type, rc; u32 inst; char url[512]; unsigned char *data; u32 size, pos, w, h; u32 *px; int ev[8]; char evtext[16]; u32 cb, user; int playing, legacy; double t0, produced; };
static struct res res_[256]; static int nres = 1;
static u32 res_new(int t, u32 inst) { int i = nres++; if (i >= 256) i = nres = 2; memset(&res_[i], 0, sizeof res_[i]); res_[i].type = t; res_[i].rc = 1; res_[i].inst = inst; return 100 + i; }
static struct res *R(u32 id) { static struct res nil; return id >= 100 && id < 356 ? &res_[id - 100] : &nil; }

/* ---- completion callbacks ---- */
struct pcb { u32 func, user; int result; double due; };
static struct pcb q[256]; static int nq;
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
static void queue_cb(u32 func, u32 user, int result, double delay) { if (nq < 256) { q[nq].func = func; q[nq].user = user; q[nq].result = result; q[nq].due = now_ms() + delay; nq++; } }
/* PP_CompletionCallback = {func,user,flags} at ARG(k..k+2): returns value for the PPAPI function */
static int finish(int k, int result) { u32 f = ARG(k); if (!f) return result; queue_cb(f, ARG(k + 1), result, 0); return -1; }
static void audio_pump(double t);
int rt_ppb_pump(void) {
  int ran = 0; double t = now_ms(); audio_pump(t);
  for (int i = 0; i < nq; i++) if (q[i].due <= t) {
    struct pcb c = q[i]; memmove(&q[i], &q[i + 1], (nq - i - 1) * sizeof q[0]); nq--; i--;
    esp -= 4; ST32(esp, (u32)c.result); esp -= 4; ST32(esp, c.user); esp -= 4; ST32(esp, 0); call_ind(c.func); esp += 12; ran++;
  }
  return ran;
}
int rt_ppb_pending(void) { return nq; }
static int g_w = 320, g_h = 240;
void rt_ppb_set_size(int w, int h) { g_w = w; g_h = h; }
u32 rt_ppb_view(void) { static u32 v; if (!v) v = res_new(R_VIEW, 1); return v; }

/* ---- handlers ---- */
#define H(n) static int n(u32 esp)
H(h_ret0) { eax = 0; return 0; }
H(h_ret1) { eax = 1; return 0; }
H(h_nop) { return 0; }
H(core_gettime) { FPUSH(now_ms() / 1000.0); return 0; }
int rt_is_main(void);
H(core_ismain) { eax = rt_is_main(); return 0; }
H(core_callmain) { if (logall < 40) { logall++; { u32 f = ebp; char b[160]; int n = 0; for (int i = 0; i < 8 && f > 0x1000; i++) { n += snprintf(b + n, 160 - n, " %x", LD32(f + 4)); f = LD32(f); } lg("CallOnMainThread ret=%x func=%x user=%x delay=%d bt:%s", LD32(esp), ARG(1), ARG(2), (int)ARG(0), b); } } queue_cb(ARG(1), ARG(2), (int)ARG(4), (double)(int)ARG(0)); return 0; }
H(core_addref) { R(ARG(0))->rc++; return 0; }
H(core_release) { R(ARG(0))->rc--; return 0; }
H(var_addref) { if (ARG(0) == V_STRING) vars[ARG(2) % 256].rc++; return 0; }
H(var_release) { return 0; }
H(var_fromutf8) { ret_var(ARG(0), V_STRING, new_str((const char *)(unsigned long)ARG(1), ARG(2))); return 1; }
H(var_toutf8) { if (ARG(0) != V_STRING) { if (ARG(4)) ST32(ARG(4), 0); eax = 0; return 0; } u32 i = ARG(2) % 256; if (ARG(4)) ST32(ARG(4), vars[i].len); eax = (u32)(unsigned long)vars[i].s; return 0; }
H(inst_bind) { eax = 1; return 0; }
H(view_getrect) { u32 r = ARG(1); ST32(r, 0); ST32(r + 4, 0); ST32(r + 8, g_w); ST32(r + 12, g_h); eax = 1; return 0; }
H(view_scale) { FPUSH(1.0); return 0; }
H(view_point) { ST32(ARG(1), 0); ST32(ARG(1) + 4, 0); eax = 1; return 0; }
H(loop_create) { eax = res_new(R_LOOP, 0); return 0; }
H(loop_main) { static u32 m; if (!m) m = res_new(R_LOOP, 0); eax = m; return 0; }
H(loop_run) { for (int g = 0; g < 100000 && nq; g++) rt_ppb_pump(); eax = 0; return 0; }
H(loop_post) { queue_cb(ARG(1), ARG(2), 0, (double)(int32_t)ARG(4)); if (logall < 40) { logall++; lg("PostWork func=%x user=%x delay=%d", ARG(1), ARG(2), (int)ARG(4)); } return 0; }
H(flash_tz) { FPUSH(0.0); return 0; }
H(flash_args) { ret_str(ARG(0), ""); return 1; }
H(flash_noproxy) { ret_var(ARG(0), V_UNDEF, 0); return 1; }
H(flash_getsetting) { u32 s = ARG(2), sr = ARG(0); switch (s) {
    case 1: ret_var(sr, V_BOOL, 1); break;                    /* 3DENABLED */
    case 2: ret_var(sr, V_BOOL, 0); break;                    /* INCOGNITO */
    case 3: ret_var(sr, V_BOOL, 1); break;                    /* STAGE3DENABLED */
    case 4: ret_str(sr, "en-US"); break;                      /* LANGUAGE */
    case 5: ret_var(sr, V_INT, 1); break;                     /* NUMCORES */
    case 6: ret_var(sr, V_INT, 1); break;                     /* LSORESTRICTIONS none */
    case 7: ret_var(sr, V_BOOL, 1); break;                    /* STAGE3DBASELINEENABLED */
    default: ret_var(sr, V_UNDEF, 0); }
  lg("PPB_Flash GetSetting %u", s); return 1; }
H(flfile_fail) { char *p = (char *)(unsigned long)ARG(1); lg("Flash_File_ModuleLocal call a1=%x path=%.100s a2=%x a3=%x", ARG(1), (ARG(1) > 0x10000 && ARG(1) < 0x20000000) ? p : "", ARG(2), ARG(3)); eax = (u32)-2; return 0; }
/* PPB_Flash_File_ModuleLocal.OpenFile(instance, path, mode, PP_FileHandle*): the sandboxed plugin reads its settings through
 * this call ("System/mms.cfg"); serve the virtual /etc/adobe/mms.cfg (AS3JIT=0, host VFILES / web VFS). */
H(flfile_open) { const char *p = (const char *)(unsigned long)ARG(1);
  if (p && !strcmp(p, "System/mms.cfg") && ARG(3)) { int fd = open("/etc/adobe/mms.cfg", O_RDONLY); lg("OpenFile %s -> fd %d", p, fd); if (fd >= 0) { ST32(ARG(3), (u32)fd); eax = 0; return 0; } }
  lg("OpenFile %s mode=%x -> notfound", p ? p : "?", ARG(2)); eax = (u32)-7; return 0; }
H(console_log) { if (ARG(2) == V_STRING) lg("PPB_Console: %s", vars[ARG(4) % 256].s); return 0; }
/* URL loading: file paths only (file:// or plain); "marker" URLs are just logged and fail */
H(req_create) { eax = res_new(R_REQ, ARG(0)); return 0; }
H(req_setprop) { struct res *r = R(ARG(0)); if (ARG(1) == 0 && ARG(2) == V_STRING) { strncpy(r->url, vars[ARG(4) % 256].s, 511); } eax = 1; return 0; }
H(ldr_create) { eax = res_new(R_LOADER, ARG(0)); return 0; }
static char swf_dir[512];
H(ldr_open) { struct res *l = R(ARG(0)), *rq = R(ARG(1)); strcpy(l->url, rq->url); lg("URLLoader open %s", l->url);
  { u32 out[2] = {0, 0}; int hr = host_fetch(l->url, out); if (hr >= 0) { l->data = (char *)(unsigned long)out[0]; l->size = out[1]; l->pos = 0; eax = finish(2, 0); return 0; } if (hr != -2) { eax = finish(2, -2); return 0; } }
  char pb[1100]; const char *p = l->url; if (!strncmp(p, "file://", 7)) p += 7; else if (!strncmp(p, "http://localhost/", 17)) { snprintf(pb, sizeof pb, "%s/%s", swf_dir, p + 17); p = pb; }
  FILE *f = fopen(p, "rb"); if (!f) { eax = finish(2, -2); return 0; }
  fseek(f, 0, SEEK_END); l->size = ftell(f); fseek(f, 0, SEEK_SET); l->data = malloc(l->size + 1); fread(l->data, 1, l->size, f); fclose(f); l->pos = 0;
  eax = finish(2, 0); return 0; }
H(ldr_resp) { u32 r = res_new(R_RESP, 0); strcpy(R(r)->url, R(ARG(0))->url); R(r)->size = R(ARG(0))->size; eax = r; return 0; }
H(ldr_read) { struct res *l = R(ARG(0)); u32 n = ARG(2); if (n > l->size - l->pos) n = l->size - l->pos; memcpy((void *)(unsigned long)ARG(1), l->data + l->pos, n); l->pos += n; eax = n; return 0; }
H(ldr_progress) { struct res *l = R(ARG(0)); if (ARG(1)) { ST32(ARG(1), l->pos); ST32(ARG(1) + 4, 0); } if (ARG(2)) { ST32(ARG(2), l->size); ST32(ARG(2) + 4, 0); } eax = 1; return 0; }
H(resp_getprop) { struct res *r = R(ARG(1)); u32 sr = ARG(0);
  switch (ARG(2)) { case 0: { char b[600]; const char *bn = strrchr(r->url, '/'); snprintf(b, sizeof b, "http://localhost/%s", bn ? bn + 1 : r->url); ret_str(sr, b); } break; case 3: ret_var(sr, V_INT, 200); break; case 4: ret_str(sr, "HTTP/1.1 200 OK"); break;
    case 5: { char b[200]; snprintf(b, sizeof b, "Content-Type: application/x-shockwave-flash\nContent-Length: %u\n", r->size); ret_str(sr, b); } break;
    default: ret_var(sr, V_UNDEF, 0); }
  return 1; }
/* Graphics2D / ImageData */
H(img_fmt) { eax = 0; return 0; }
H(img_create) { u32 sz = ARG(2); u32 r = res_new(R_IMG, ARG(0)); R(r)->w = LD32(sz); R(r)->h = LD32(sz + 4); R(r)->px = calloc(R(r)->w * R(r)->h + 1, 4); eax = r; return 0; }
H(img_describe) { struct res *r = R(ARG(0)); u32 d = ARG(1); ST32(d, 0); ST32(d + 4, r->w); ST32(d + 8, r->h); ST32(d + 12, r->w * 4); eax = 1; return 0; }
H(img_map) { eax = (u32)(unsigned long)R(ARG(0))->px; return 0; }
H(g2d_create) { u32 sz = ARG(1); u32 r = res_new(R_G2D, ARG(0)); R(r)->w = LD32(sz); R(r)->h = LD32(sz + 4); R(r)->px = calloc(R(r)->w * R(r)->h + 1, 4); eax = r; return 0; }
H(g2d_describe) { struct res *r = R(ARG(0)); ST32(ARG(1), r->w); ST32(ARG(1) + 4, r->h); if (ARG(2)) ST32(ARG(2), 1); eax = 1; return 0; }
H(g2d_paint) { struct res *g = R(ARG(0)), *im = R(ARG(1)); int dx = (int)LD32(ARG(2)), dy = (int)LD32(ARG(2) + 4);
  int sx = 0, sy = 0, sw = im->w, sh = im->h; if (ARG(3)) { sx = LD32(ARG(3)); sy = LD32(ARG(3) + 4); sw = LD32(ARG(3) + 8); sh = LD32(ARG(3) + 12); }
  for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) { int X = dx + x, Y = dy + y; if (X >= 0 && Y >= 0 && X < (int)g->w && Y < (int)g->h) g->px[Y * g->w + X] = im->px[(sy + y) * im->w + sx + x]; }
  return 0; }
H(g2d_replace) { struct res *g = R(ARG(0)), *im = R(ARG(1)); u32 n = im->w * im->h; if (n > g->w * g->h) n = g->w * g->h; memcpy(g->px, im->px, n * 4); return 0; }
static unsigned fb_[1024 * 768];
H(g2d_flush) { struct res *g = R(ARG(0)); u32 w = g->w > 1024 ? 1024 : g->w, h = g->h > 768 ? 768 : g->h;
  for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) fb_[y * 1024 + x] = g->px[y * g->w + x];
  host_present(fb_, w, h); eax = finish(1, 0); return 0; }
/* Graphics3D */
H(g3d_maxval) { if (ARG(2)) ST32(ARG(2), 8192); eax = 0; return 0; }
H(g3d_create) { u32 r = res_new(R_G3D, ARG(0)); lg("Graphics3D Create inst=%u -> %u", ARG(0), r); host_gl("#create", 0); eax = r; return 0; }
H(g3d_resize) { lg("Graphics3D ResizeBuffers %u %u", ARG(1), ARG(2)); host_gl("#resize", esp + 4); eax = 0; return 0; }
H(g3d_swap) { host_gl("#swap", esp + 4); eax = finish(1, 0); return 0; }
/* a URLLoader already opened on the document (what the browser hands to PPP_Instance.HandleDocumentLoad for an <embed src=...>) */
extern char swf_url[600];
u32 rt_ppb_doc_loader(const char *url) {
  u32 id = res_new(R_LOADER, 1); struct res *l = R(id); strncpy(l->url, url, 511); const char *p = l->url; if (!strncmp(p, "file://", 7)) p += 7;
  FILE *f = fopen(p, "rb"); if (!f) return 0; fseek(f, 0, SEEK_END); l->size = ftell(f); fseek(f, 0, SEEK_SET); l->data = malloc(l->size + 1); fread(l->data, 1, l->size, f); fclose(f);
  { const char *bn = strrchr(l->url, '/'); if (bn) { snprintf(swf_dir, sizeof swf_dir, "%.*s", (int)(bn - l->url), l->url); } snprintf(swf_url, sizeof swf_url, "http://localhost/%s", bn ? bn + 1 : l->url); }
  { char b[600]; snprintf(b, sizeof b, "doc loader %s: %u bytes", l->url, l->size); host_log(b); } return id;
}
char swf_url[600] = "http://localhost/movie.swf";
static char page_url[600] = "http://localhost/page.html";
void rt_ppb_set_url(const char *u, const char *pg) { if (u && *u) snprintf(swf_url, sizeof swf_url, "%s", u); if (pg && *pg) snprintf(page_url, sizeof page_url, "%s", pg); }
static const char *const vdep_names[] = {"AddRef","Release","VarFromUtf8","VarToUtf8","HasProperty","HasMethod","GetProperty","GetAllPropertyNames","SetProperty","RemoveProperty","Call","Construct","IsInstanceOf","CreateObject","CreateObjectWithModuleDeprecated"};
static const struct ppb_iface vdep_if = {"PPB_Var(Deprecated);0.3", 15, vdep_names, "--v---v---vv-vv"};

void rt_ppb_set_page(const char *u) { strncpy(page_url, u, 599); }
H(url_plugin) { { u32 f = ebp; char b[200]; int n = 0; for (int i = 0; i < 6 && f > 0x1000; i++) { n += snprintf(b + n, 200 - n, " %x", LD32(f + 4)); f = LD32(f); } lg("GetPluginInstanceURL bt:%s", b); } if (ARG(2)) memset((void *)(unsigned long)ARG(2), 0, 80); ret_str(ARG(0), swf_url); return 1; }
H(url_doc) { if (ARG(2)) memset((void *)(unsigned long)ARG(2), 0, 80); ret_str(ARG(0), page_url); return 1; }
H(crypto_rand) { unsigned char *p = (unsigned char *)(unsigned long)ARG(0); for (u32 i = 0; i < ARG(1); i++) p[i] = (unsigned char)(rand() >> 7); return 0; }
H(fs_screen) { ST32(ARG(1), 1024); ST32(ARG(1) + 4, 768); eax = 1; return 0; }
/* minimal page scripting: window{1}.location{2}.href, window.document{3}.URL; everything else undefined */
H(win_get) { ret_var(ARG(0), 6, 1); return 1; }
H(vd_getprop) { u32 obj = ARG(3), sr = ARG(0); const char *n = ARG(5) == V_STRING ? vars[ARG(7) % 256].s : ""; lg("scripting GetProperty obj=%u '%s'", obj, n);
  if (ARG(1) == 6 && obj == 1 && (!strcmp(n, "top") || !strcmp(n, "parent") || !strcmp(n, "self") || !strcmp(n, "window"))) ret_var(sr, 6, 1);
  else if (ARG(1) == 6 && obj == 1 && !strcmp(n, "location")) ret_var(sr, 6, 2);
  else if (ARG(1) == 6 && obj == 2 && !strcmp(n, "protocol")) ret_str(sr, "file:"); else if (ARG(1) == 6 && obj == 1 && !strcmp(n, "document")) ret_var(sr, 6, 3);
  else if (ARG(1) == 6 && obj == 3 && !strcmp(n, "location")) ret_var(sr, 6, 2);
  else if (ARG(1) == 6 && ((obj == 2 && !strcmp(n, "href")) || (obj == 3 && (!strcmp(n, "URL") || !strcmp(n, "baseURI"))))) ret_str(sr, page_url);
  else ret_var(sr, V_UNDEF, 0);
  return 1; }
H(gl_generic) { return 0; }   /* replaced per slot in ppb_get */

/* ---- PPB_CharSet(Dev): UTF16ToCharSet / CharSetToUTF16 (the plugin converts mms.cfg text through it) ---- */
static int cs_kind(const char *n) {   /* 0 utf8, 1 utf16le, 2 utf16be, 3 latin1/ascii */
  if (!n) return 0;
  if (!strncasecmp(n, "utf-16be", 8)) return 2;
  if (!strncasecmp(n, "utf-16", 6) || !strncasecmp(n, "ucs-2", 5)) return 1;
  if (!strncasecmp(n, "iso-8859", 8) || !strncasecmp(n, "latin", 5) || !strncasecmp(n, "us-ascii", 8) || !strncasecmp(n, "ascii", 5) || !strncasecmp(n, "windows-125", 11)) return 3;
  return 0;
}
H(cs_to_utf16) {   /* u16 *CharSetToUTF16(inst, const char *in, u32 len, const char *cs, u32 on_err, u32 *outlen) */
  const unsigned char *in = (const unsigned char *)(unsigned long)ARG(1); u32 len = ARG(2); int k = cs_kind((const char *)(unsigned long)ARG(3));
  unsigned short *o = malloc(2 * (len + 2)); u32 n = 0, i = 0;
  while (i < len) {
    u32 c;
    if (k == 0) { unsigned b = in[i++]; if (b < 0x80) c = b; else if (b >= 0xc0 && b < 0xe0 && i < len) c = ((b & 0x1f) << 6) | (in[i++] & 0x3f); else if (b >= 0xe0 && b < 0xf0 && i + 1 < len) { c = ((b & 0xf) << 12) | ((in[i] & 0x3f) << 6) | (in[i + 1] & 0x3f); i += 2; } else if (b >= 0xf0 && i + 2 < len) { c = ((b & 7) << 18) | ((in[i] & 0x3f) << 12) | ((in[i + 1] & 0x3f) << 6) | (in[i + 2] & 0x3f); i += 3; } else c = 0xfffd; }
    else if (k == 3) c = in[i++];
    else { if (i + 1 >= len) break; c = k == 1 ? in[i] | (in[i + 1] << 8) : (in[i] << 8) | in[i + 1]; i += 2; }
    if (c >= 0x10000) { c -= 0x10000; o = realloc(o, 2 * (len + 4 + n)); o[n++] = 0xd800 + (c >> 10); o[n++] = 0xdc00 + (c & 0x3ff); } else o[n++] = c;
  }
  o[n] = 0; if (ARG(5)) ST32(ARG(5), n); eax = (u32)(unsigned long)o; return 0;
}
H(cs_from_utf16) { /* char *UTF16ToCharSet(inst, const u16 *in, u32 len, const char *cs, u32 on_err, u32 *outlen) */
  const unsigned short *in = (const unsigned short *)(unsigned long)ARG(1); u32 len = ARG(2); int k = cs_kind((const char *)(unsigned long)ARG(3));
  unsigned char *o = malloc(4 * len + 4); u32 n = 0;
  for (u32 i = 0; i < len; i++) {
    u32 c = in[i]; if (c >= 0xd800 && c < 0xdc00 && i + 1 < len) c = 0x10000 + ((c - 0xd800) << 10) + (in[++i] - 0xdc00);
    if (k == 0) { if (c < 0x80) o[n++] = c; else if (c < 0x800) { o[n++] = 0xc0 | (c >> 6); o[n++] = 0x80 | (c & 0x3f); } else if (c < 0x10000) { o[n++] = 0xe0 | (c >> 12); o[n++] = 0x80 | ((c >> 6) & 0x3f); o[n++] = 0x80 | (c & 0x3f); } else { o[n++] = 0xf0 | (c >> 18); o[n++] = 0x80 | ((c >> 12) & 0x3f); o[n++] = 0x80 | ((c >> 6) & 0x3f); o[n++] = 0x80 | (c & 0x3f); } }
    else if (k == 3) o[n++] = c < 256 ? c : '?';
    else if (k == 1) { o[n++] = c & 255; o[n++] = c >> 8; } else { o[n++] = c >> 8; o[n++] = c & 255; }
  }
  o[n] = o[n + 1] = o[n + 2] = o[n + 3] = 0; if (ARG(5)) ST32(ARG(5), n); eax = (u32)(unsigned long)o; return 0;
}
H(cs_default) { ret_str(ARG(0), "UTF-8"); return 1; }
/* ---- PPB_BrowserFont_Trusted;1.0: device fonts rendered by the host (canvas 2D measureText/fillText via host_font) ----
   res: url = face, ev[0]=family ev[1]=size(px) ev[2]=weight(0..8) ev[3]=italic ev[4]=small_caps. */
static const char *var_cstr(u32 type, u32 val) { return type == V_STRING ? vars[val % 256].s : ""; }
static const char *font_css(struct res *f) {
  static char css[700]; static const char *gen[] = {"sans-serif", "serif", "sans-serif", "monospace"};
  snprintf(css, sizeof css, "%s%s%d %dpx \"%s\", %s", f->ev[3] ? "italic " : "", "", (f->ev[2] + 1) * 100, f->ev[1] ? f->ev[1] : 12, f->url, gen[f->ev[0] & 3]); return css; }
H(bf_families) { static const char fam[] = "Arial\0Courier New\0Times New Roman\0Verdana\0Georgia\0Helvetica\0Tahoma\0Trebuchet MS\0Comic Sans MS\0Impact\0Lucida Console\0Times\0Courier\0DejaVu Sans\0Liberation Sans";
  ret_var(ARG(0), V_STRING, new_str(fam, sizeof fam - 1)); return 1; }
H(bf_create) { u32 d = ARG(1); u32 r = res_new(R_FONT, ARG(0)); struct res *f = R(r);
  snprintf(f->url, sizeof f->url, "%s", var_cstr(LD32(d), LD32(d + 8))); f->ev[0] = LD32(d + 16); f->ev[1] = LD32(d + 20); f->ev[2] = LD32(d + 24); f->ev[3] = LD32(d + 28); f->ev[4] = LD32(d + 32);
  eax = r; return 0; }
H(bf_is) { eax = R(ARG(0))->type == R_FONT; return 0; }
static void bf_metrics(struct res *f, int *m) { m[0] = m[1] = m[2] = m[3] = m[4] = 0; if (host_font(1, font_css(f), "", (u32)(unsigned long)m, 0) < 0) { int s = f->ev[1] ? f->ev[1] : 12; m[1] = s * 9 / 10; m[2] = s - m[1] + 1; m[0] = m[3] = m[1] + m[2]; m[4] = s / 2; } }
H(bf_describe) { struct res *f = R(ARG(0)); if (f->type != R_FONT) { eax = 0; return 0; } u32 d = ARG(1), m = ARG(2);
  if (d) { ret_var(d, V_STRING, new_str(f->url, strlen(f->url))); ST32(d + 16, f->ev[0]); ST32(d + 20, f->ev[1]); ST32(d + 24, f->ev[2]); ST32(d + 28, f->ev[3]); ST32(d + 32, f->ev[4]); ST32(d + 36, 0); ST32(d + 40, 0); ST32(d + 44, 0); }
  if (m) { int mm[5]; bf_metrics(f, mm); for (int i = 0; i < 5; i++) ST32(m + 4 * i, mm[i]); }
  eax = 1; return 0; }
static int bf_width(struct res *f, const char *t, int n) { char b[2048]; if (n > 2047) n = 2047; memcpy(b, t, n); b[n] = 0;
  int w = host_font(0, font_css(f), b, 0, 0); if (w < 0) w = n * (f->ev[1] ? f->ev[1] : 12) * 55 / 100; return w; }
H(bf_measure) { struct res *f = R(ARG(0)); const char *t = var_cstr(LD32(ARG(1)), LD32(ARG(1) + 8)); eax = f->type == R_FONT ? bf_width(f, t, strlen(t)) : 0; return 0; }
H(bf_charoff) { struct res *f = R(ARG(0)); const char *t = var_cstr(LD32(ARG(1)), LD32(ARG(1) + 8)); int px = (int)ARG(2), cu = 0, i = 0, n = strlen(t); eax = 0; if (f->type != R_FONT) return 0;
  while (i < n) { int j = i + 1; unsigned char c = t[i]; int len = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1; j = i + len > n ? n : i + len;
    int w0 = bf_width(f, t, i), w1 = bf_width(f, t, j); if (px < (w0 + w1) / 2) break; cu += len == 4 ? 2 : 1; i = j; }
  eax = cu; return 0; }
H(bf_pixoff) { struct res *f = R(ARG(0)); const char *t = var_cstr(LD32(ARG(1)), LD32(ARG(1) + 8)); u32 off = ARG(2); int i = 0, n = strlen(t); eax = 0; if (f->type != R_FONT) return 0;
  for (u32 cu = 0; i < n && cu < off; ) { unsigned char c = t[i]; int len = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1; i += len; cu += len == 4 ? 2 : 1; }
  eax = bf_width(f, t, i > n ? n : i); return 0; }
H(bf_draw) { struct res *f = R(ARG(0)), *im = R(ARG(1)); const char *t = var_cstr(LD32(ARG(2)), LD32(ARG(2) + 8)); u32 pos = ARG(3), color = ARG(4), clip = ARG(5); eax = 0;
  if (f->type != R_FONT || im->type != R_IMG || !im->px || !*t) return 0;
  int x0 = (int)LD32(pos), y0 = (int)LD32(pos + 4), m[5]; bf_metrics(f, m); int tw = bf_width(f, t, strlen(t)) + 4, th = m[1] + m[2] + 2; if (tw < 1 || th < 1) return 0;
  unsigned char *cv = calloc((size_t)tw * th, 4); int ok = host_font(2, font_css(f), t, (u32)(unsigned long)cv, (u32)tw | ((u32)th << 16));
  if (ok >= 0) { int cx = 0, cy = 0, cw = im->w, ch = im->h; if (clip) { cx = (int)LD32(clip); cy = (int)LD32(clip + 4); cw = cx + (int)LD32(clip + 8); ch = cy + (int)LD32(clip + 12); }
    if (cx < 0) cx = 0; if (cy < 0) cy = 0; if (cw > (int)im->w) cw = im->w; if (ch > (int)im->h) ch = im->h;
    int ca = color >> 24, cr = (color >> 16) & 255, cg = (color >> 8) & 255, cb = color & 255; int top = y0 - m[1];
    for (int y = 0; y < th; y++) { int dy = top + y; if (dy < cy || dy >= ch) continue;
      for (int x = 0; x < tw; x++) { int dx = x0 + x; if (dx < cx || dx >= cw) continue; unsigned a = cv[(y * tw + x) * 4 + 3] * ca / 255; if (!a) continue;
        u32 *d = &im->px[dy * im->w + dx]; u32 o = *d; unsigned ia = 255 - a;
        unsigned na = a + (o >> 24) * ia / 255, nr = (cr * a + ((o >> 16) & 255) * ia) / 255, ng = (cg * a + ((o >> 8) & 255) * ia) / 255, nb = (cb * a + (o & 255) * ia) / 255;
        *d = (na << 24) | (nr << 16) | (ng << 8) | nb; } } }
  free(cv); eax = ok >= 0; return 0; }

H(mem_alloc) { eax = (u32)(unsigned long)malloc(ARG(0)); return 0; }
H(mem_free) { free((void *)(unsigned long)ARG(0)); return 0; }


/* PPB_OpenGLES2ChromiumMapSub: [0] MapBufferSubDataCHROMIUM(ctx,target,offset,size,access) [1] UnmapBufferSubDataCHROMIUM(ctx,mem)
   [2] MapTexSubImage2DCHROMIUM(ctx,target,level,x,y,w,h,format,type,access) [3] UnmapTexSubImage2DCHROMIUM(ctx,mem).
   Mapped memory is plain malloc; the upload happens at Unmap through BufferSubData/TexSubImage2D. */
static struct { u32 mem; int tex; u32 p[10]; } maps_[16];
static u32 ms_args[12];
static u32 map_new(int tex) { for (int i = 0; i < 16; i++) if (!maps_[i].mem) { maps_[i].tex = tex; return i; } return 0; }
static int bpp_(u32 fmt, u32 type) { if (type == 0x8363 || type == 0x8033 || type == 0x8034) return 2; switch (fmt) { case 0x1907: return 3; case 0x1906: case 0x1909: return 1; case 0x190a: return 2; default: return 4; } }
H(ms_mapbuf) { int i = map_new(0); u32 sz = ARG(3); void *m = calloc(sz + 16, 1); maps_[i].mem = (u32)(unsigned long)m; for (int k = 0; k < 5; k++) maps_[i].p[k] = ARG(k); eax = maps_[i].mem; return 0; }
H(ms_maptex) { int i = map_new(1); u32 sz = ARG(5) * ARG(6) * bpp_(ARG(7), ARG(8)); void *m = calloc(sz + 16, 1); maps_[i].mem = (u32)(unsigned long)m; for (int k = 0; k < 10; k++) maps_[i].p[k] = ARG(k); eax = maps_[i].mem; return 0; }
H(ms_unmap) { u32 mem = ARG(1); for (int i = 0; i < 16; i++) if (maps_[i].mem == mem && mem) {
    u32 *p = maps_[i].p; if (maps_[i].tex) { ms_args[0] = p[0]; for (int k = 1; k < 9; k++) ms_args[k] = p[k]; ms_args[9] = mem; host_gl("TexSubImage2D", (u32)(unsigned long)ms_args); }
    else { ms_args[0] = p[0]; ms_args[1] = p[1]; ms_args[2] = p[2]; ms_args[3] = p[3]; ms_args[4] = mem; host_gl("BufferSubData", (u32)(unsigned long)ms_args); }
    free((void *)(unsigned long)mem); maps_[i].mem = 0; break; }
  eax = 0; return 0; }


/* ---- input events (PPP_InputEvent.HandleInputEvent): the host builds an event resource with rt_ppb_input_new, then calls the plugin ---- */
/* ev[0]=type ev[1]=modifiers ev[2]=button ev[3]=x ev[4]=y ev[5]=clickcount ev[6]=keycode ev[7]=movement(packed x,y shorts) */
u32 rt_ppb_input_new(int type, int mods, int button, int x, int y, int clicks, int keycode, const char *text) {
  u32 r = res_new(R_INPUT, 1); struct res *e = R(r); e->ev[0] = type; e->ev[1] = mods; e->ev[2] = button; e->ev[3] = x; e->ev[4] = y; e->ev[5] = clicks; e->ev[6] = keycode;
  if (text) snprintf(e->evtext, sizeof e->evtext, "%s", text); return r; }
H(in_req) { lg("InputEvent Request classes=%x", ARG(1)); eax = 0; return 0; }
H(in_is) { eax = R(ARG(0))->type == R_INPUT; return 0; }
H(in_type) { eax = R(ARG(0))->ev[0]; return 0; }
H(in_ts) { FPUSH(now_ms() / 1000.0); return 0; }
H(in_mods) { eax = R(ARG(0))->ev[1]; return 0; }
H(in_button) { eax = R(ARG(0))->ev[2]; return 0; }
H(in_pos) { struct res *e = R(ARG(1)); ST32(ARG(0), e->ev[3]); ST32(ARG(0) + 4, e->ev[4]); eax = ARG(0); return 1; }
H(in_clicks) { eax = R(ARG(0))->ev[5]; return 0; }
H(wh_delta) { struct res *e = R(ARG(1)); float f[2] = { (float)(int)e->ev[3], (float)(int)e->ev[4] }; memcpy((void *)(unsigned long)ARG(0), f, 8); eax = ARG(0); return 1; }   /* wheel: x,y slots carry the delta (wheel units: 120 = one tick) */
H(wh_ticks) { struct res *e = R(ARG(1)); float f[2] = { (float)(int)e->ev[3] / 120.0f, (float)(int)e->ev[4] / 120.0f }; memcpy((void *)(unsigned long)ARG(0), f, 8); eax = ARG(0); return 1; }
H(wh_page) { eax = R(ARG(0))->ev[5]; return 0; }
H(in_move) { ST32(ARG(0), 0); ST32(ARG(0) + 4, 0); eax = ARG(0); return 1; }
H(in_keycode) { eax = R(ARG(0))->ev[6]; return 0; }
H(in_text) { ret_str(ARG(0), R(ARG(1))->evtext); return 1; }
H(in_code) { ret_str(ARG(0), ""); return 1; }

/* ---- PPB_AudioConfig / PPB_Audio / PPB_AudioOutput(Dev): the plugin's audio callback is driven from the pump in real time
   (frames due = elapsed * rate + 3 buffers lead); output goes to host_audio_write (node: WAV dump, browser: WebAudio) ---- */
H(ac_create) { u32 r = res_new(R_ACFG, ARG(0)); R(r)->w = ARG(1); R(r)->h = ARG(2); lg("AudioConfig Create rate=%u frames=%u -> %u", ARG(1), ARG(2), r); eax = r; return 0; }
H(ac_recommend) { u32 n = ARG(2); if (n < 64) n = 64; if (n > 32768) n = 32768; eax = n; return 0; }
H(ac_rate) { eax = R(ARG(0))->type == R_ACFG ? R(ARG(0))->w : 0; return 0; }
H(ac_frames) { eax = R(ARG(0))->type == R_ACFG ? R(ARG(0))->h : 0; return 0; }
H(ac_is) { eax = R(ARG(0))->type == R_ACFG; return 0; }
H(ac_recrate) { eax = 44100; return 0; }
H(au_create_legacy) { u32 r = res_new(R_AUDIO, ARG(0)); struct res *a = R(r), *c = R(ARG(1)); a->legacy = 1; a->w = c->w; a->h = c->h; a->cb = ARG(2); a->user = ARG(3); a->ev[4] = ARG(1); lg("Audio Create cfg=%u cb=%x -> %u", ARG(1), ARG(2), r); eax = r; return 0; }
H(ao_create) { eax = res_new(R_AUDIO, ARG(0)); return 0; }
H(au_is) { eax = R(ARG(0))->type == R_AUDIO; return 0; }
H(ao_enum) { lg("AudioOutput EnumerateDevices -> 0 devices"); eax = finish(3, 0); return 0; }
H(ao_monitor) { eax = 0; return 0; }
H(ao_open) { struct res *a = R(ARG(0)), *c = R(ARG(2)); a->w = c->w; a->h = c->h; a->cb = ARG(3); a->user = ARG(4); a->ev[4] = ARG(2); a->legacy = 0; lg("AudioOutput Open rate=%u frames=%u cb=%x", a->w, a->h, a->cb); eax = finish(5, 0); return 0; }
H(ao_getcfg) { eax = R(ARG(0))->ev[4]; return 0; }
H(ao_start) { struct res *a = R(ARG(0)); if (a->type == R_AUDIO && a->cb) { if (!a->data) a->data = malloc(a->h * 4 + 64); a->playing = 1; a->t0 = now_ms(); a->produced = 0; lg("Audio StartPlayback %u", ARG(0)); eax = 1; } else eax = 0; return 0; }
H(ao_stop) { R(ARG(0))->playing = 0; eax = 1; return 0; }
H(ao_close) { R(ARG(0))->playing = 0; return 0; }
static void audio_pump(double t) {
  for (int i = 1; i < 256; i++) { struct res *a = &res_[i]; if (a->type != R_AUDIO || !a->playing || !a->cb || !a->h) continue;
    double due = (t - a->t0) * a->w / 1000.0 + 3.0 * a->h; int n = 0;
    while (a->produced < due && n++ < 8) {
      u32 sz = a->h * 4, sv = esp; memset(a->data, 0, sz);
      if (a->legacy) { esp -= 4; ST32(esp, a->user); esp -= 4; ST32(esp, sz); esp -= 4; ST32(esp, (u32)(unsigned long)a->data); }
      else { double lat = 0.02; u32 w[2]; memcpy(w, &lat, 8); esp -= 4; ST32(esp, a->user); esp -= 4; ST32(esp, w[1]); esp -= 4; ST32(esp, w[0]); esp -= 4; ST32(esp, sz); esp -= 4; ST32(esp, (u32)(unsigned long)a->data); }
      esp -= 4; ST32(esp, 0); call_ind(a->cb); esp = sv;
      host_audio_write(a->data, a->h, a->w, 2, 2); a->produced += a->h; }
  }
}
static const struct { const char *iface, *fn; ppb_h h; } reg[] = {
  {"PPB_AudioConfig", "CreateStereo16Bit", ac_create}, {"PPB_AudioConfig", "RecommendSampleFrameCount", ac_recommend}, {"PPB_AudioConfig", "IsAudioConfig", ac_is}, {"PPB_AudioConfig", "GetSampleRate", ac_rate}, {"PPB_AudioConfig", "GetSampleFrameCount", ac_frames}, {"PPB_AudioConfig", "RecommendSampleRate", ac_recrate},
  {"PPB_Audio", "Create", au_create_legacy}, {"PPB_Audio", "IsAudio", au_is}, {"PPB_Audio", "GetCurrentConfig", ao_getcfg}, {"PPB_Audio", "StartPlayback", ao_start}, {"PPB_Audio", "StopPlayback", ao_stop},
  {"PPB_AudioOutput(Dev)", "Create", ao_create}, {"PPB_AudioOutput(Dev)", "IsAudioOutput", au_is}, {"PPB_AudioOutput(Dev)", "EnumerateDevices", ao_enum}, {"PPB_AudioOutput(Dev)", "MonitorDeviceChange", ao_monitor}, {"PPB_AudioOutput(Dev)", "Open", ao_open}, {"PPB_AudioOutput(Dev)", "GetCurrentConfig", ao_getcfg}, {"PPB_AudioOutput(Dev)", "StartPlayback", ao_start}, {"PPB_AudioOutput(Dev)", "StopPlayback", ao_stop}, {"PPB_AudioOutput(Dev)", "Close", ao_close},
  {"PPB_CharSet(Dev)", "UTF16ToCharSet", cs_from_utf16}, {"PPB_CharSet(Dev)", "CharSetToUTF16", cs_to_utf16}, {"PPB_CharSet_Trusted", "UTF16ToCharSet", cs_from_utf16}, {"PPB_CharSet_Trusted", "CharSetToUTF16", cs_to_utf16},
  {"PPB_CharSet(Dev)", "GetDefaultCharSet", cs_default}, {"PPB_CharSet_Trusted", "GetDefaultCharSet", cs_default},
  {"PPB_Memory(Dev)", "MemAlloc", mem_alloc}, {"PPB_Memory(Dev)", "MemFree", mem_free},
  {"PPB_Core", "AddRefResource", core_addref}, {"PPB_Core", "ReleaseResource", core_release}, {"PPB_Core", "GetTime", core_gettime}, {"PPB_Core", "GetTimeTicks", core_gettime},
  {"PPB_Core", "CallOnMainThread", core_callmain}, {"PPB_Core", "IsMainThread", core_ismain},
  {"PPB_Var", "AddRef", var_addref}, {"PPB_Var", "Release", var_release}, {"PPB_Var", "VarFromUtf8", var_fromutf8}, {"PPB_Var", "VarToUtf8", var_toutf8},
  {"PPB_Instance", "BindGraphics", inst_bind}, {"PPB_Instance", "IsFullFrame", h_ret1},
  {"PPB_View", "IsView", h_ret1}, {"PPB_View", "GetRect", view_getrect}, {"PPB_View", "IsVisible", h_ret1}, {"PPB_View", "IsPageVisible", h_ret1}, {"PPB_View", "GetClipRect", view_getrect},
  {"PPB_View", "GetDeviceScale", view_scale}, {"PPB_View", "GetCSSScale", view_scale}, {"PPB_View", "GetScrollOffset", view_point},
  {"PPB_MessageLoop", "Create", loop_create}, {"PPB_MessageLoop", "GetForMainThread", loop_main}, {"PPB_MessageLoop", "GetCurrent", loop_main},
  {"PPB_MessageLoop", "Run", loop_run}, {"PPB_MessageLoop", "PostWork", loop_post},
  {"PPB_Flash", "GetLocalTimeZoneOffset", flash_tz}, {"PPB_Flash", "GetCommandLineArgs", flash_args}, {"PPB_Flash", "GetProxyForURL", flash_noproxy},
  {"PPB_Flash", "GetSetting", flash_getsetting}, {"PPB_Flash", "IsRectTopmost", h_ret1}, {"PPB_Flash", "SetCrashData", h_ret1},
  {"PPB_Flash_File_ModuleLocal", "CreateThreadAdapterForInstance", h_ret1}, {"PPB_Flash_File_ModuleLocal", "OpenFile", flfile_open}, {"PPB_Flash_File_ModuleLocal", "QueryFile", flfile_fail},
  {"PPB_Flash_File_ModuleLocal", "RenameFile", flfile_fail}, {"PPB_Flash_File_ModuleLocal", "DeleteFileOrDir", flfile_fail}, {"PPB_Flash_File_ModuleLocal", "CreateDir", flfile_fail},
  {"PPB_Flash_File_ModuleLocal", "GetDirContents", flfile_fail}, {"PPB_Flash_File_ModuleLocal", "CreateTemporaryFile", flfile_fail},
  {"PPB_Console", "Log", console_log},
  {"PPB_URLRequestInfo", "Create", req_create}, {"PPB_URLRequestInfo", "SetProperty", req_setprop}, {"PPB_URLRequestInfo", "IsURLRequestInfo", h_ret1},
  {"PPB_URLLoader", "Create", ldr_create}, {"PPB_URLLoader", "Open", ldr_open}, {"PPB_URLLoader", "GetResponseInfo", ldr_resp}, {"PPB_URLLoaderTrusted", "GrantUniversalAccess", h_ret0}, {"PPB_URLLoader", "ReadResponseBody", ldr_read},
  {"PPB_URLLoader", "GetDownloadProgress", ldr_progress}, {"PPB_URLLoader", "IsURLLoader", h_ret1},
  {"PPB_URLResponseInfo", "GetProperty", resp_getprop}, {"PPB_URLResponseInfo", "IsURLResponseInfo", h_ret1},
  {"PPB_ImageData", "GetNativeImageDataFormat", img_fmt}, {"PPB_ImageData", "IsImageDataFormatSupported", h_ret1}, {"PPB_ImageData", "Create", img_create},
  {"PPB_ImageData", "Describe", img_describe}, {"PPB_ImageData", "Map", img_map}, {"PPB_ImageData", "IsImageData", h_ret1},
  {"PPB_Graphics2D", "Create", g2d_create}, {"PPB_Graphics2D", "Describe", g2d_describe}, {"PPB_Graphics2D", "PaintImageData", g2d_paint},
  {"PPB_Graphics2D", "ReplaceContents", g2d_replace}, {"PPB_Graphics2D", "Flush", g2d_flush}, {"PPB_Graphics2D", "IsGraphics2D", h_ret1},
  {"PPB_Graphics3D", "GetAttribMaxValue", g3d_maxval}, {"PPB_Graphics3D", "Create", g3d_create}, {"PPB_Graphics3D", "IsGraphics3D", h_ret1},
  {"PPB_Graphics3D", "ResizeBuffers", g3d_resize}, {"PPB_Graphics3D", "SwapBuffers", g3d_swap},
  {"PPB_URLUtil(Dev)", "GetDocumentURL", url_doc}, {"PPB_URLUtil(Dev)", "GetPluginInstanceURL", url_plugin}, {"PPB_Crypto(Dev)", "GetRandomBytes", crypto_rand},
  {"PPB_FlashFullscreen", "GetScreenSize", fs_screen}, {"PPB_FlashFullscreen", "IsFullscreen", h_ret0},
  {"PPB_Var(Deprecated)", "GetProperty", vd_getprop}, {"PPB_Instance_Private", "GetWindowObject", win_get},
  {"PPB_InputEvent", "RequestInputEvents", in_req}, {"PPB_InputEvent", "RequestFilteringInputEvents", in_req}, {"PPB_InputEvent", "ClearInputEventRequest", h_nop},
  {"PPB_InputEvent", "IsInputEvent", in_is}, {"PPB_InputEvent", "GetType", in_type}, {"PPB_InputEvent", "GetTimeStamp", in_ts}, {"PPB_InputEvent", "GetModifiers", in_mods},
  {"PPB_MouseInputEvent", "IsMouseInputEvent", in_is}, {"PPB_MouseInputEvent", "GetButton", in_button}, {"PPB_MouseInputEvent", "GetPosition", in_pos},
  {"PPB_MouseInputEvent", "GetClickCount", in_clicks}, {"PPB_MouseInputEvent", "GetMovement", in_move},
  {"PPB_KeyboardInputEvent", "IsKeyboardInputEvent", in_is}, {"PPB_KeyboardInputEvent", "GetKeyCode", in_keycode}, {"PPB_KeyboardInputEvent", "GetCharacterText", in_text},
  {"PPB_KeyboardInputEvent", "GetCode", in_code}, {"PPB_WheelInputEvent", "IsWheelInputEvent", in_is}, {"PPB_WheelInputEvent", "GetDelta", wh_delta}, {"PPB_WheelInputEvent", "GetTicks", wh_ticks}, {"PPB_WheelInputEvent", "GetScrollByPage", wh_page},
  {"PPB_BrowserFont_Trusted", "GetFontFamilies", bf_families}, {"PPB_BrowserFont_Trusted", "Create", bf_create}, {"PPB_BrowserFont_Trusted", "IsFont", bf_is},
  {"PPB_BrowserFont_Trusted", "Describe", bf_describe}, {"PPB_BrowserFont_Trusted", "DrawTextAt", bf_draw}, {"PPB_BrowserFont_Trusted", "MeasureText", bf_measure},
  {"PPB_BrowserFont_Trusted", "CharacterOffsetForPixel", bf_charoff}, {"PPB_BrowserFont_Trusted", "PixelOffsetForCharacter", bf_pixoff},
  {0, 0, 0}
};

static int ppb_known(const char *n) {
  static const char *no[] = { "PPB_Flash_Print", "PPB_Flash_DRM", "PPB_MouseLock", "PPB_GLESChromiumTextureMapping", "PPB_Gamepad", "PPB_VideoDecoder", 0 };
  for (int i = 0; no[i]; i++) if (!strncmp(n, no[i], strlen(no[i]))) return 0;
  return 1;
}
static u32 ppb_get(const char *name) {
  int i; for (i = 0; i < nif; i++) if (!strcmp(ifname[i], name)) break;
  if (i == nif) {
    if (nif >= PPB_MAXIF) return 0;
    ifname[nif++] = strdup(name); ifdef_[i] = 0;
    for (int k = 0; k < PPB_NIFACES; k++) if (!strcmp(ppb_ifaces[k].name, name)) ifdef_[i] = &ppb_ifaces[k];
    if (!ifdef_[i] && !strcmp(name, vdep_if.name)) ifdef_[i] = &vdep_if;
    char base[64]; strncpy(base, name, 63); char *sc = strchr(base, ';'); if (sc) *sc = 0;
    int gl = !strncmp(name, "PPB_OpenGLES2", 13) && !strcmp(base, "PPB_OpenGLES2");
    if (ifdef_[i]) for (int s = 0; s < ifdef_[i]->n && s < PPB_NSLOT; s++) {
      slotname[i][s] = ifdef_[i]->slots[s];
      for (int r = 0; reg[r].iface; r++) if (!strcmp(reg[r].iface, base) && !strcmp(reg[r].fn, ifdef_[i]->slots[s])) handlers[i][s] = reg[r].h;
      (void)gl;
    }
    if (!strncmp(base, "PPB_OpenGLES2ChromiumMapSub", 27)) { handlers[i][0] = ms_mapbuf; handlers[i][1] = ms_unmap; handlers[i][2] = ms_maptex; handlers[i][3] = ms_unmap; }
  }
  u32 tab = (u32)(unsigned long)calloc(PPB_NSLOT, 4);
  for (int s = 0; s < PPB_NSLOT; s++) ST32(tab + 4 * s, PPB_BASE + (i * PPB_NSLOT + s) * 16);
  return tab;
}
u32 rt_ppb_get_fn(void) { return PPB_BASE + PPB_MAXIF * PPB_NSLOT * 16; }
int rt_ppb_call(u32 t) {
  char b[200];
  if (t == rt_ppb_get_fn()) {   /* const void *PPB_GetInterface(const char *name) */
    const char *n = (const char *)(unsigned long)ARG(0);
    u32 r = ppb_known(n) ? ppb_get(n) : 0;
    snprintf(b, sizeof b, "PPB_GetInterface %s -> %x", n, r); host_log(b);
    eax = r; esp += 4; return 1;
  }
  u32 k = (t - PPB_BASE) / 16; if (k >= PPB_MAXIF * PPB_NSLOT) return 0;
  int ii = k / PPB_NSLOT, ss = k % PPB_NSLOT; const char *sn = slotname[ii][ss];
  if (trace_all && handlers[ii][ss] && strcmp(ifname[ii], "PPB_Flash;13.0")) lg("PPB %s.%s a0=%x a1=%x a2=%x", ifname[ii], sn ? sn : "?", ARG(0), ARG(1), ARG(2));
  if (handlers[ii][ss]) { int sret = handlers[ii][ss](esp); esp += 4 + (sret ? 4 : 0); return 1; }
  if (!strncmp(ifname[ii], "PPB_OpenGLES2;", 14) && sn) { eax = host_gl(sn, esp + 4); esp += 4; return 1; }
  snprintf(b, sizeof b, "PPB call %s[%u]%s%s a0=%x a1=%x a2=%x", ifname[ii], ss, sn ? " " : "", sn ? sn : "", ARG(0), ARG(1), ARG(2)); host_log(b);
  if (ifdef_[ii] && ss < ifdef_[ii]->n && ifdef_[ii]->rets[ss] == 'v') { ret_var(ARG(0), V_UNDEF, 0); esp += 8; return 1; }   /* unhandled PP_Var-returning call: undefined */
  if (ifdef_[ii] && ss < ifdef_[ii]->n && ifdef_[ii]->rets[ss] == 'd') FPUSH(0.0);
  eax = 0; esp += 4; return 1;
}
u32 rt_ppp_init(u32 fn) {
  esp -= 4; ST32(esp, rt_ppb_get_fn()); esp -= 4; ST32(esp, 0x1234); esp -= 4; ST32(esp, 0);
  call_ind(fn); esp += 8; return eax;
}
u32 rt_ppp_getif(u32 fn, const char *name) {
  esp -= 4; ST32(esp, (u32)(unsigned long)name); esp -= 4; ST32(esp, 0); call_ind(fn); esp += 4; return eax;
}

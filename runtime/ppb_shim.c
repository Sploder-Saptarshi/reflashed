/* PPAPI "browser" side for libpepflashplayer.so: PPB_GetInterface + PPB_* function tables.
   Slot names come from the real Pepper headers (tools/gen_ppb.py -> ppb_names.h). Each (interface, slot) gets a fake address
   (PPB_BASE + (iface*NSLOT+slot)*16); calls reach rt_ppb_call(), which runs a handler from the registry below, or logs and returns 0.
   Resources/vars live in small tables here; completion callbacks are queued and run by rt_ppb_pump() from the host event loop. */
#define _GNU_SOURCE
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
int rt_host_fetch(const char *url, u32 *out);   /* libc_shim.c: browser fetch(url) -> malloc'd body in out[0], length out[1]; returns length, -status on HTTP error, -1 failure, -2 host without fetch */
__attribute__((import_module("env"), import_name("host_font"))) int host_font(int op, const char *css, const char *text, u32 a, u32 b);
__attribute__((import_module("env"), import_name("host_gl"))) u32 host_gl(const char *name, u32 argp);
#ifndef PPB_BASE
#define PPB_BASE 0xf4000000u
#endif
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
enum { R_NONE, R_LOOP, R_REQ, R_LOADER, R_RESP, R_G2D, R_IMG, R_G3D, R_VIEW, R_INPUT, R_ACFG, R_AUDIO, R_FONT, R_FMENU, R_FLOOP };
struct res { int type, rc; u32 inst; char url[512]; unsigned char *data; u32 size, pos, w, h; u32 *px; int ev[8]; char evtext[16]; u32 cb, user; int playing, legacy; double t0, produced; void *x; int ns; u32 ocb, ouser, rcb, ruser, rbuf, rn; };   /* x: request = struct nrq, response = status line; ns: loader net state (1 opening, 2 open, 3 failed) */
static struct res res_[256]; static int nres = 1;
/* A resource slot owns its pixel/data buffers: freed when the last reference is released (a slot is reused only after that). */
struct nrq { char method[16]; char *hdr; unsigned char *body; u32 blen, bcap; int cred, follow, recup, recdn; };
static int nnet, netlog; static void net_close(u32 id); __attribute__((import_module("env"), import_name("host_vfs"))) int host_vfs(int op, int a, int b, int c); void rt_sleep_ms(int ms);
static void res_free_bufs(struct res *r) { if (r->type == R_LOADER && r->ns) net_close(100 + (u32)(r - res_)); if (r->type == R_REQ && r->x) { struct nrq *q = r->x; free(q->hdr); free(q->body); } free(r->x); r->x = 0; free(r->px); free(r->data); r->px = 0; r->data = 0; }
static u32 res_new(int t, u32 inst) { int i = -1; for (int k = 0; k < 255 && i < 0; k++) { int j = 1 + ((nres - 1 + k) % 255 + 255) % 255; if (res_[j].rc <= 0) i = j; }   /* next free slot after the last one handed out */
  if (i < 0) { i = nres; if (i >= 256 || i < 1) i = 1; res_free_bufs(&res_[i]); }   /* all 255 live (a leak in the plugin): recycle round-robin */
  nres = i + 1; memset(&res_[i], 0, sizeof res_[i]); res_[i].type = t; res_[i].rc = 1; res_[i].inst = inst; return 100 + i; }
static struct res *R(u32 id) { static struct res nil; return id >= 100 && id < 356 ? &res_[id - 100] : &nil; }

/* ---- completion callbacks ---- */
struct pcb { u32 func, user; int result; double due; u32 loop; };   /* loop 0 = main thread loop (run by the JS pump), else the PPB_MessageLoop resource of a thread that called Run */
static struct pcb q[256]; static int nq;
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
static void queue_cb_l(u32 loop, u32 func, u32 user, int result, double delay) { if (nq < 256) { q[nq].loop = loop; q[nq].func = func; q[nq].user = user; q[nq].result = result; q[nq].due = now_ms() + delay; nq++; } }
static void queue_cb(u32 func, u32 user, int result, double delay) { queue_cb_l(0, func, user, result, delay); }
/* PP_CompletionCallback = {func,user,flags} at ARG(k..k+2): returns value for the PPAPI function */
static int finish(int k, int result) { u32 f = ARG(k); if (!f) return result; queue_cb(f, ARG(k + 1), result, 0); return -1; }
static void audio_pump(double t);
static void net_poll(void);
static int pump_loop(u32 loop) {
  if (!loop) net_poll();
  int ran = 0; double t = now_ms(); audio_pump(t);
  for (int i = 0; i < nq; i++) if (q[i].loop == loop && q[i].due <= t) {
    struct pcb c = q[i]; memmove(&q[i], &q[i + 1], (nq - i - 1) * sizeof q[0]); nq--; i = -1;   /* a callback may yield and let other coroutines edit the queue: rescan */
    esp -= 4; ST32(esp, (u32)c.result); esp -= 4; ST32(esp, c.user); esp -= 4; ST32(esp, 0); call_ind(c.func); esp += 8; ran++;   /* RET popped the return slot; 2 args remain (+12 leaked 4 bytes per callback, fatal inside a nested Run) */
  }
  return ran;
}
static int fm_complete(void);
static int names_dirty_p(void); static void names_refresh(void);
int rt_ppb_pump(void) { int r = pump_loop(0) + fm_complete(); if (names_dirty_p()) names_refresh(); return r; }
int rt_ppb_pending(void) { return nq; }
static int g_w = 320, g_h = 240; static double g_dsf = 1.0;
/* View rect in DIP (CSS px) and PPB_View::GetDeviceScale (milli, 0/absent = 1000): the plugin renders w*scale x h*scale device pixels. Hosts call it before DidChangeView. */
void rt_ppb_set_size(int w, int h, int dsf_milli) { g_w = w; g_h = h; g_dsf = dsf_milli > 0 ? dsf_milli / 1000.0 : 1.0; }
u32 rt_ppb_view(void) { static u32 v; if (!v) { v = res_new(R_VIEW, 1); R(v)->rc = 1 << 20; } return v; }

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
H(core_release) { struct res *r = R(ARG(0)); if (r->type && --r->rc <= 0) res_free_bufs(r); return 0; }
H(var_addref) { if (ARG(0) == V_STRING) vars[ARG(2) % 256].rc++; return 0; }
H(var_release) { return 0; }
H(var_fromutf8) { ret_var(ARG(0), V_STRING, new_str((const char *)(unsigned long)ARG(1), ARG(2))); return 1; }
H(var_toutf8) { if (ARG(0) != V_STRING) { if (ARG(4)) ST32(ARG(4), 0); eax = 0; return 0; } u32 i = ARG(2) % 256; if (ARG(4)) ST32(ARG(4), vars[i].len); eax = (u32)(unsigned long)vars[i].s; return 0; }
H(inst_bind) { eax = 1; return 0; }
H(view_getrect) { u32 r = ARG(1); ST32(r, 0); ST32(r + 4, 0); ST32(r + 8, g_w); ST32(r + 12, g_h); eax = 1; return 0; }
H(view_scale) { FPUSH(g_dsf); return 0; }
H(view_cssscale) { FPUSH(1.0); return 0; }
H(view_point) { ST32(ARG(1), 0); ST32(ARG(1) + 4, 0); eax = 1; return 0; }
H(loop_create) { eax = res_new(R_LOOP, 0); return 0; }
static u32 main_loop, quit_loop[16]; static int nquit;
H(loop_main) { if (!main_loop) main_loop = res_new(R_LOOP, 0); eax = main_loop; return 0; }
void rt_sleep_ms(int ms);
H(loop_run) { u32 l = ARG(0);
  if (l == main_loop) { for (int g = 0; g < 100000 && nq; g++) rt_ppb_pump(); eax = 0; return 0; }
  /* a worker thread's own message loop: run only its callbacks, sleep (yield to other coroutines) until PostQuit */
  for (int g = 0; g < 100000000; g++) { int q_ = 0; for (int i = 0; i < nquit; i++) if (quit_loop[i] == l) q_ = 1; if (q_) break; if (!pump_loop(l)) rt_sleep_ms(2); }
  eax = 0; return 0; }
H(loop_quit) { if (nquit < 16) quit_loop[nquit++] = ARG(0); eax = 0; return 0; }
H(loop_post) { queue_cb_l(ARG(0) == main_loop ? 0 : ARG(0), ARG(1), ARG(2), 0, (double)(int32_t)ARG(4)); if (logall < 40) { logall++; lg("PostWork func=%x user=%x delay=%d", ARG(1), ARG(2), (int)ARG(4)); } return 0; }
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
/* ---- in-memory VFS behind PPB_Flash_File_ModuleLocal (WritableRoot / #SharedObjects / Pepper Data) ----
 * Paths are '/'-separated and relative to the module-local root. File data lives in malloc'd buffers. OpenFile returns a virtual fd
 * (>= VFD_BASE) which libc_shim.c routes (read/write/lseek/close/fstat, and fdopen -> fopencookie FILE*) back here.
 * "System/mms.cfg" keeps the old read-only behaviour (real fd on the host VFILES / web vfs file).
 * Persistence: host_vfs() lets the host (web/pp.js: localStorage) restore entries at first use and store/delete on close/delete. */
__attribute__((import_module("env"), import_name("host_vfs"))) int host_vfs(int op, int a, int b, int c);   /* 5 (buf,len) trace text to host; 0 count; 1 (i,buf,sz) path -> data length; 2 (i,dst) data; 3 (path,data,len) save (path ending in '/' = dir); 4 (path) delete */
#define VFD_BASE 0x4000
#define VN_MAX 1024
#define VH_MAX 64
struct vnode { char *path; int dir; u8 *data; u32 len, cap; double mtime, ctime; int nopen; };
static struct vnode vn[VN_MAX]; static int vfs_ready;
static struct vhandle { int node, used, w; u32 pos; } vh[VH_MAX];
static double vnow(void) { return (double)time(NULL); }
static int vnorm(char *out, const char *in) { /* strip leading/trailing '/', drop empty and "." parts; -1 on ".." */
  int n = 0; while (*in) { while (*in == '/') in++; const char *e = in; while (*e && *e != '/') e++; int l = (int)(e - in);
    if (l == 2 && in[0] == '.' && in[1] == '.') return -1; if (l && !(l == 1 && in[0] == '.')) { if (n) out[n++] = '/'; if (n + l > 500) return -1; memcpy(out + n, in, l); n += l; } in = e; }
  out[n] = 0; return n; }
static int vfind(const char *p) { for (int i = 0; i < VN_MAX; i++) if (vn[i].path && !strcmp(vn[i].path, p)) return i; return -1; }
static int vslot(void) { for (int i = 0; i < VN_MAX; i++) if (!vn[i].path && !vn[i].nopen) { free(vn[i].data); memset(&vn[i], 0, sizeof vn[i]); return i; } return -1; }
static int vmk(const char *p, int dir, const u8 *data, u32 len) { int i = vslot(); if (i < 0) return -1; vn[i].path = strdup(p); vn[i].dir = dir; vn[i].ctime = vn[i].mtime = vnow();
  if (len) { vn[i].data = malloc(len); memcpy(vn[i].data, data, len); vn[i].len = vn[i].cap = len; } return i; }
static void vinit(void) { if (vfs_ready) return; vfs_ready = 1; vmk("", 1, 0, 0);
  int n = host_vfs(0, 0, 0, 0); for (int k = 0; k < n; k++) { char b[512]; int dl = host_vfs(1, k, (int)(long)b, sizeof b); if (dl < 0) continue; int l = (int)strlen(b), dir = l && b[l - 1] == '/'; char q[512]; if (vnorm(q, b) < 0 || !q[0]) continue;
    u8 *d = dl ? malloc(dl) : 0; if (dl) host_vfs(2, k, (int)(long)d, 0); if (vfind(q) < 0) vmk(q, dir, d, dl); free(d); }
  if (n > 0) lg("VFS restored %d entries from host", n); }
static int trace_path(const char *p) { size_t l = strlen(p); return l >= 12 && !strcmp(p + l - 12, "flashlog.txt"); }
static void vsave(int i) { if (!vn[i].path || !vn[i].path[0] || trace_path(vn[i].path)) return; char b[520]; snprintf(b, sizeof b, vn[i].dir ? "%s/" : "%s", vn[i].path); host_vfs(3, (int)(long)b, (int)(long)vn[i].data, vn[i].dir ? 0 : (int)vn[i].len); }
static void vdel1(int i) { char b[520]; snprintf(b, sizeof b, vn[i].dir ? "%s/" : "%s", vn[i].path); host_vfs(4, (int)(long)b, 0, 0); free(vn[i].path); vn[i].path = 0; if (!vn[i].nopen) { free(vn[i].data); vn[i].data = 0; } }
static int vparents(const char *p) { char b[512]; for (const char *s = p; (s = strchr(s, '/')); s++) { int l = (int)(s - p); memcpy(b, p, l); b[l] = 0; int i = vfind(b); if (i < 0) { if (vmk(b, 1, 0, 0) < 0) return -2; vsave(vfind(b)); } else if (!vn[i].dir) return -21; } return 0; }
static int vchild(const char *dir, const char *p) { size_t l = strlen(dir); if (!l) return p[0] != 0 && !strchr(p, '/'); return !strncmp(p, dir, l) && p[l] == '/' && !strchr(p + l + 1, '/'); }
H(flfile_open) { const char *p = (const char *)(unsigned long)ARG(1); u32 fl = ARG(2), out = ARG(3); char q[512];
  if (p && (!strcmp(p, "System/mms.cfg") || !strcmp(p, "System/mm.cfg")) && out) { int fd = open(!strcmp(p, "System/mm.cfg") ? "/etc/adobe/mm.cfg" : "/etc/adobe/mms.cfg", O_RDONLY); lg("OpenFile %s -> fd %d", p, fd); if (fd >= 0) { ST32(out, (u32)fd); eax = 0; return 0; } }
  vinit(); if (!p || !out || vnorm(q, p) <= 0) { eax = (u32)-4; return 0; }
  int i = vfind(q), r = 0;
  if (i >= 0 && vn[i].dir) r = -7; else if (i >= 0 && (fl & 4) && (fl & 16)) r = -21; else if (i < 0 && !(fl & 4)) r = -20;
  else if (i < 0) { if ((r = vparents(q)) == 0) { i = vmk(q, 0, 0, 0); if (i < 0) r = -8; } }
  int h = 0; if (!r) { for (h = 0; h < VH_MAX && vh[h].used; h++); if (h == VH_MAX) r = -2; }
  if (!r) { if ((fl & 8) && (fl & 2)) { vn[i].len = 0; vn[i].mtime = vnow(); } vh[h].used = 1; vh[h].node = i; vh[h].w = (fl & 2) != 0; vh[h].pos = 0; vn[i].nopen++; ST32(out, VFD_BASE + h); if (fl & 4) vsave(i); }
  lg("OpenFile %s flags=%x -> %d%s", q, fl, r, r ? "" : " (vfs)"); eax = (u32)r; return 0; }
H(flfile_query) { const char *p = (const char *)(unsigned long)ARG(1); u32 o = ARG(2); char q[512]; vinit(); if (!p || !o || vnorm(q, p) < 0) { eax = (u32)-4; return 0; }
  int i = vfind(q); if (i < 0) { eax = (u32)-20; return 0; } memset((void *)(unsigned long)o, 0, 40); u64 sz = vn[i].dir ? 0 : vn[i].len; memcpy((void *)(unsigned long)o, &sz, 8);
  ST32(o + 8, vn[i].dir ? 1 : 0); memcpy((void *)(unsigned long)(o + 16), &vn[i].ctime, 8); memcpy((void *)(unsigned long)(o + 24), &vn[i].mtime, 8); memcpy((void *)(unsigned long)(o + 32), &vn[i].mtime, 8); eax = 0; return 0; }
H(flfile_mkdir) { const char *p = (const char *)(unsigned long)ARG(1); char q[512]; vinit(); if (!p || vnorm(q, p) <= 0) { eax = (u32)-4; return 0; }
  int i = vfind(q), r = 0; if (i >= 0) r = vn[i].dir ? 0 : -21; else if ((r = vparents(q)) == 0) { i = vmk(q, 1, 0, 0); if (i < 0) r = -8; else vsave(i); } lg("CreateDir %s -> %d", q, r); eax = (u32)r; return 0; }
H(flfile_dir) { const char *p = (const char *)(unsigned long)ARG(1); u32 o = ARG(2); char q[512]; vinit(); if (!p || !o || vnorm(q, p) < 0) { eax = (u32)-4; return 0; }
  int d = vfind(q); if (d < 0) { eax = (u32)-20; return 0; } if (!vn[d].dir) { eax = (u32)-7; return 0; }
  int n = 0; for (int i = 0; i < VN_MAX; i++) if (vn[i].path && i != d && vchild(q, vn[i].path)) n++;
  u32 *c = malloc(8); u32 *e = calloc(n ? n : 1, 8); c[0] = n; c[1] = (u32)(unsigned long)e; n = 0;
  for (int i = 0; i < VN_MAX; i++) if (vn[i].path && i != d && vchild(q, vn[i].path)) { const char *b = strrchr(vn[i].path, '/'); b = b ? b + 1 : vn[i].path; e[2 * n] = (u32)(unsigned long)strdup(b); e[2 * n + 1] = vn[i].dir; n++; }
  ST32(o, (u32)(unsigned long)c); lg("GetDirContents %s -> %d entries", q, n); eax = 0; return 0; }
H(flfile_freedir) { u32 c = ARG(1); if (c) { u32 *cc = (u32 *)(unsigned long)c; u32 *e = (u32 *)(unsigned long)cc[1]; for (u32 k = 0; k < cc[0]; k++) free((void *)(unsigned long)e[2 * k]); free(e); free(cc); } return 0; }
static void vmv(int i, const char *to) { char b[520]; snprintf(b, sizeof b, vn[i].dir ? "%s/" : "%s", vn[i].path); host_vfs(4, (int)(long)b, 0, 0); free(vn[i].path); vn[i].path = strdup(to); vsave(i); }
H(flfile_rename) { const char *a = (const char *)(unsigned long)ARG(1), *b = (const char *)(unsigned long)ARG(2); char qa[512], qb[512]; vinit(); if (!a || !b || vnorm(qa, a) <= 0 || vnorm(qb, b) <= 0) { eax = (u32)-4; return 0; }
  int i = vfind(qa), r = 0; if (i < 0) r = -20; else { int j = vfind(qb); if (j >= 0 && j != i) { if (vn[j].dir) r = -21; else vdel1(j); } if (!r && (r = vparents(qb)) == 0) {
    size_t la = strlen(qa); for (int k = 0; k < VN_MAX; k++) if (vn[k].path && k != i && vn[k].path[la] == '/' && !strncmp(vn[k].path, qa, la)) { char t[520]; snprintf(t, sizeof t, "%s%s", qb, vn[k].path + la); vmv(k, t); }
    vmv(i, qb); } } lg("RenameFile %s -> %s : %d", qa, qb, r); eax = (u32)r; return 0; }
H(flfile_delete) { const char *p = (const char *)(unsigned long)ARG(1); int rec = ARG(2) & 255; char q[512]; vinit(); if (!p || vnorm(q, p) <= 0) { eax = (u32)-4; return 0; }
  int i = vfind(q), r = 0; if (i < 0) r = -20; else { size_t l = strlen(q); int kids = 0; for (int k = 0; k < VN_MAX; k++) if (vn[k].path && k != i && !strncmp(vn[k].path, q, l) && vn[k].path[l] == '/') kids++;
    if (kids && !rec) r = -2; else { for (int k = 0; k < VN_MAX; k++) if (vn[k].path && k != i && !strncmp(vn[k].path, q, l) && vn[k].path[l] == '/') vdel1(k); vdel1(i); } } lg("DeleteFileOrDir %s rec=%d -> %d", q, rec, r); eax = (u32)r; return 0; }
H(flfile_fail) { char *p = (char *)(unsigned long)ARG(1); lg("Flash_File_ModuleLocal call a1=%x path=%.100s a2=%x a3=%x", ARG(1), (ARG(1) > 0x10000 && ARG(1) < 0x20000000) ? p : "", ARG(2), ARG(3)); eax = (u32)-2; return 0; }
/* virtual-fd back end used by libc_shim.c */
int vfs_isfd(int fd) { return fd >= VFD_BASE && fd < VFD_BASE + VH_MAX && vh[fd - VFD_BASE].used; }
void rt_trace_hook(u32 fmt, u32 txt) { const char *f = (const char *)(unsigned long)fmt, *t = (const char *)(unsigned long)txt; if (!f || !t || strcmp(f, "%s")) return; size_t n = strlen(t); host_vfs(5, (int)(long)t, (int)n, 0); if (!n || t[n - 1] != '\n') host_vfs(5, (int)(long)"\n", 1, 0); }   /* trace()/log text -> host (tools/trace_patch.py) */
long vfs_rw(int fd, void *buf, unsigned long n, int wr) { struct vhandle *h = &vh[fd - VFD_BASE]; struct vnode *v = &vn[h->node];
  if (wr) { if (!h->w) return -1; if ((u64)h->pos + n > 0x7fffffff) return -1; if (h->pos + n > v->cap) { u32 nc = (u32)((h->pos + n) * 2 + 64); v->data = realloc(v->data, nc); v->cap = nc; }
    if (h->pos > v->len) memset(v->data + v->len, 0, h->pos - v->len); memcpy(v->data + h->pos, buf, n); if (v->path && trace_path(v->path)) { lg("trace write %d", (int)n); host_vfs(5, (int)(long)buf, (int)n, 0); } /* trace() text -> host (flashlog.txt sink) */ h->pos += n; if (h->pos > v->len) v->len = h->pos; v->mtime = vnow(); return (long)n; }
  if (h->pos >= v->len) return 0; if (n > v->len - h->pos) n = v->len - h->pos; memcpy(buf, v->data + h->pos, n); h->pos += n; return (long)n; }
long vfs_seek(int fd, long long off, int wh) { struct vhandle *h = &vh[fd - VFD_BASE]; long long np = wh == 0 ? off : wh == 1 ? (long long)h->pos + off : (long long)vn[h->node].len + off; if (np < 0 || np > 0x7fffffff) return -1; h->pos = (u32)np; return (long)np; }
long vfs_size(int fd) { return vn[vh[fd - VFD_BASE].node].len; }
int vfs_close(int fd) { struct vhandle *h = &vh[fd - VFD_BASE]; if (!h->used) return -1; struct vnode *v = &vn[h->node]; if (h->w && v->path) vsave(h->node); h->used = 0; if (--v->nopen == 0 && !v->path) { free(v->data); memset(v, 0, sizeof *v); } return 0; }
static ssize_t ck_read(void *c, char *b, size_t n) { return vfs_rw((int)(long)c, b, n, 0); } static ssize_t ck_write(void *c, const char *b, size_t n) { return vfs_rw((int)(long)c, (void *)b, n, 1); }
static int ck_seek(void *c, off_t *o, int wh) { long r = vfs_seek((int)(long)c, *o, wh); if (r < 0) return -1; *o = r; return 0; } static int ck_close(void *c) { return vfs_close((int)(long)c); }
FILE *vfs_fdopen(int fd, const char *mode) { cookie_io_functions_t f = { ck_read, ck_write, ck_seek, ck_close }; FILE *fp = fopencookie((void *)(long)fd, mode, f); if (fp && vn[vh[fd - VFD_BASE].node].path && trace_path(vn[vh[fd - VFD_BASE].node].path)) setvbuf(fp, 0, _IONBF, 0); /* trace lines reach the host at once */ return fp; }
H(console_log) { if (ARG(2) == V_STRING) lg("PPB_Console: %s", vars[ARG(4) % 256].s); return 0; }
/* URL loading: file paths only (file:// or plain); "marker" URLs are just logged and fail */
H(req_create) { eax = res_new(R_REQ, ARG(0)); return 0; }
/* Session 45: full URLRequest networking. PPB_URLRequestInfo keeps method/headers/body/credential flags in a struct nrq (res.x); URLLoader.Open hands them to the host
   (host_vfs ops 10..18, web/pp.js netOp: fetch streaming; web/pp_worker.js: sync XHR, whole body buffered). Completion is polled: net_poll() (from pump_loop(0)) asks the host whether
   the headers / the next chunk are there and queues the PPAPI callback, so no suspending import and no JSPI context to save. */
static struct nrq *nrq_of(struct res *r) { if (!r->x) { struct nrq *q = calloc(1, sizeof *q); q->follow = 1; r->x = q; } return r->x; }
H(req_setprop) { struct res *r = R(ARG(0)); u32 p = ARG(1), t = ARG(2), v = ARG(4); if (r->type != R_REQ) { eax = 0; return 0; } struct nrq *q = nrq_of(r); const char *s = t == V_STRING ? vars[v % 256].s : "";
  if (netlog < 60) { netlog++; lg("URLRequest SetProperty %u type=%u val=%s%.200s", p, t, t == V_STRING ? "" : "#", t == V_STRING ? s : (t == V_BOOL || t == V_INT ? (v ? "1" : "0") : "?")); }
  switch (p) { case 0: if (t == V_STRING) strncpy(r->url, s, 511); break;
    case 1: if (t == V_STRING) snprintf(q->method, sizeof q->method, "%s", s); break;
    case 2: if (t == V_STRING) { free(q->hdr); q->hdr = strdup(s); } break;
    case 4: q->follow = v & 1; break; case 5: q->recdn = v & 1; break; case 6: q->recup = v & 1; break; case 9: q->cred = v & 1; break;
    default: break; }   /* 3 STREAMTOFILE, 7 CUSTOMREFERRERURL, 8 ALLOWCROSSORIGINREQUESTS (the browser decides: CORS), 10..13: ignored */
  eax = 1; return 0; }
H(req_appenddata) { struct res *r = R(ARG(0)); u32 p = ARG(1), n = ARG(2); if (r->type != R_REQ) { eax = 0; return 0; } struct nrq *q = nrq_of(r);
  if (q->blen + n > q->bcap) { q->bcap = (q->blen + n) * 2 + 64; q->body = realloc(q->body, q->bcap); } memcpy(q->body + q->blen, (void *)(unsigned long)p, n); q->blen += n;
  if (netlog < 60) { netlog++; lg("URLRequest AppendDataToBody %u bytes (total %u)", n, q->blen); } eax = 1; return 0; }
H(req_appendfile) { lg("URLRequest AppendFileToBody: unsupported"); eax = 0; return 0; }
H(ldr_create) { eax = res_new(R_LOADER, ARG(0)); return 0; }
static char swf_dir[512];
static void net_close(u32 id) { struct res *l = R(id); if (l->type == R_LOADER && l->ns) { host_vfs(16, (int)id, 0, 0); l->ns = 0; l->ocb = l->rcb = 0; if (nnet > 0) nnet--; } }
static char *net_str(u32 id, int which) { int n = host_vfs(12, (int)id, which, 0); char *s = malloc((n > 0 ? n : 0) + 1); if (n > 0) host_vfs(13, (int)id, which, (int)(long)s); s[n > 0 ? n : 0] = 0; return s; }
static void net_poll(void) { if (!nnet) return;
  for (int i = 1; i < 256; i++) { struct res *l = &res_[i]; if (l->type != R_LOADER || !l->ns) continue; u32 id = 100 + i;
    if (l->ns == 1 && l->ocb) { int p = host_vfs(11, (int)id, 0, 0); if (p) { l->ns = p > 0 ? 2 : 3; queue_cb(l->ocb, l->ouser, p > 0 ? 0 : -2, 0); l->ocb = 0; } }
    if (l->ns == 2 && l->rcb) { int n = host_vfs(14, (int)id, (int)l->rbuf, (int)l->rn); if (n) { queue_cb(l->rcb, l->ruser, n == -3 ? 0 : n < 0 ? -2 : n, 0); l->rcb = 0; } } } }
H(ldr_open) { struct res *l = R(ARG(0)), *rq = R(ARG(1)); u32 lid = ARG(0); struct nrq *q = rq->x; strcpy(l->url, rq->url);
  const char *m = q && q->method[0] ? q->method : (q && q->blen ? "POST" : "GET");
  lg("URLLoader open %s %s hdr=[%.300s] body=%u cred=%d follow=%d", m, l->url, q && q->hdr ? q->hdr : "", q ? q->blen : 0, q ? q->cred : 0, q ? q->follow : 1);
  u32 sp[10] = {(u32)(unsigned long)l->url, (u32)(unsigned long)m, (u32)(unsigned long)(q ? q->hdr : 0), (u32)(unsigned long)(q ? q->body : 0), q ? q->blen : 0, q ? q->cred : 0, q ? q->follow : 1, q ? q->recup : 0, q ? q->recdn : 0, 0};
  net_close(lid);
  if (host_vfs(10, (int)lid, (int)(long)sp, 0) == 0) { l->ns = 1; nnet++; l->pos = 0;
    if (ARG(2)) { l->ocb = ARG(2); l->ouser = ARG(3); eax = (u32)-1; return 0; }
    int p; while (!(p = host_vfs(11, (int)lid, 0, 0))) rt_sleep_ms(2); l->ns = p > 0 ? 2 : 3; eax = p > 0 ? 0 : (u32)-2; return 0; }
  char pb[1100]; const char *p = l->url; if (!strncmp(p, "file://", 7)) p += 7; else if (!strncmp(p, "http://localhost/", 17)) { snprintf(pb, sizeof pb, "%s/%s", swf_dir, p + 17); p = pb; }
  FILE *f = fopen(p, "rb"); if (!f) { eax = finish(2, -2); return 0; }
  fseek(f, 0, SEEK_END); l->size = ftell(f); fseek(f, 0, SEEK_SET); l->data = malloc(l->size + 1); fread(l->data, 1, l->size, f); fclose(f); l->pos = 0;
  eax = finish(2, 0); return 0; }
H(ldr_resp) { u32 lid = ARG(0); u32 r = res_new(R_RESP, 0); struct res *p = R(r), *l = R(lid);
  if (l->ns == 2) { char *u = net_str(lid, 0); snprintf(p->url, sizeof p->url, "%s", u); free(u); p->x = net_str(lid, 3); p->data = (unsigned char *)net_str(lid, 4); p->size = strlen((char *)p->data); p->ev[0] = host_vfs(18, (int)lid, 0, 0); p->ev[1] = 1;
    lg("URLLoader GetResponseInfo status=%d %s", p->ev[0], (char *)p->x); }
  else { strcpy(p->url, l->url); p->size = l->size; }
  eax = r; return 0; }
H(ldr_read) { struct res *l = R(ARG(0)); u32 n = ARG(2);
  if (l->ns) { u32 id = ARG(0); int k = host_vfs(14, (int)id, (int)ARG(1), (int)n); if (k > 0) { eax = k; return 0; } if (k == -3) { eax = 0; return 0; } if (k < 0) { eax = (u32)-2; return 0; }
    if (ARG(3)) { l->rcb = ARG(3); l->ruser = ARG(4); l->rbuf = ARG(1); l->rn = n; eax = (u32)-1; return 0; }
    while (!(k = host_vfs(14, (int)id, (int)ARG(1), (int)n))) rt_sleep_ms(2); eax = k > 0 ? k : k == -3 ? 0 : (u32)-2; return 0; }
  if (n > l->size - l->pos) n = l->size - l->pos; memcpy((void *)(unsigned long)ARG(1), l->data + l->pos, n); l->pos += n; eax = n; return 0; }
static void put64(u32 p, int v) { ST32(p, (u32)v); ST32(p + 4, v < 0 ? 0xffffffffu : 0); }
H(ldr_progress) { struct res *l = R(ARG(0)); if (l->ns) { int o[4] = {0, -1, 0, 0}; host_vfs(15, (int)ARG(0), (int)(long)o, 0); if (ARG(1)) put64(ARG(1), o[0]); if (ARG(2)) put64(ARG(2), o[1]); eax = 1; return 0; }
  if (ARG(1)) { ST32(ARG(1), l->pos); ST32(ARG(1) + 4, 0); } if (ARG(2)) { ST32(ARG(2), l->size); ST32(ARG(2) + 4, 0); } eax = 1; return 0; }
H(ldr_upprogress) { struct res *l = R(ARG(0)); int o[4] = {0, -1, 0, 0}; if (l->ns) host_vfs(15, (int)ARG(0), (int)(long)o, 0); if (ARG(1)) put64(ARG(1), o[2]); if (ARG(2)) put64(ARG(2), o[3]); eax = l->ns ? 1 : 0; return 0; }
H(ldr_close) { net_close(ARG(0)); return 0; }
H(resp_getprop) { struct res *r = R(ARG(1)); u32 sr = ARG(0);
  if (r->ev[1] == 1) { switch (ARG(2)) { case 0: ret_str(sr, r->url); break; case 1: case 2: ret_str(sr, ""); break; case 3: ret_var(sr, V_INT, (u32)r->ev[0]); break; case 4: ret_str(sr, r->x ? (char *)r->x : ""); break; case 5: ret_str(sr, (char *)r->data); break; default: ret_var(sr, V_UNDEF, 0); } return 1; }
  switch (ARG(2)) { case 0: { char b[600]; const char *bn = strrchr(r->url, '/'); snprintf(b, sizeof b, "http://localhost/%s", bn ? bn + 1 : r->url); ret_str(sr, b); } break; case 3: ret_var(sr, V_INT, 200); break; case 4: ret_str(sr, "HTTP/1.1 200 OK"); break;
    case 5: { char b[200]; snprintf(b, sizeof b, "Content-Type: application/x-shockwave-flash\nContent-Length: %u\n", r->size); ret_str(sr, b); } break;
    default: ret_var(sr, V_UNDEF, 0); }
  return 1; }
/* Graphics2D / ImageData */
H(img_fmt) { eax = 0; return 0; }
H(img_create) { u32 sz = ARG(2); u32 r = res_new(R_IMG, ARG(0)); R(r)->w = LD32(sz); R(r)->h = LD32(sz + 4); { size_t n = (size_t)R(r)->w * R(r)->h + 1; R(r)->px = ARG(3) ? calloc(n, 4) : malloc(n * 4); } eax = r; return 0; }   /* Session 36: init_to_zero is always 0 from Flash (sizes vary per call, up to 14 MB; exact-size pooling never hit), so skip calloc's memset: 5.6% of rainbow. dlmalloc recycles the freed chunks (Session 31 free-on-release stays). */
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
int rt_ppb_no3d;   /* 1: Graphics3D Create fails, so Flash draws through Graphics2D (native host tools/native/pp, ?g2d=1) */
void rt_ppb_set_no3d(int on) { rt_ppb_no3d = on; }
H(g3d_create) { if (rt_ppb_no3d) { lg("Graphics3D Create refused (no3d)"); eax = 0; return 0; } u32 r = res_new(R_G3D, ARG(0)); lg("Graphics3D Create inst=%u -> %u", ARG(0), r); host_gl("#create", 0); eax = r; return 0; }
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

/* ---- ExternalInterface / page scripting (Session 49) ----
   Flash's AS3 ExternalInterface is plain AS3 that talks to the page through PPB_Instance_Private::ExecuteScript(js) (the __flash__ helper script,
   "try { __flash__toXML(fn(args)) } catch (e) { "<exception>" }" calls, __flash__addCallback(element, name)) and the instance's scriptable object
   (PPB_Var(Deprecated)::CreateObject + PPP_Class_Deprecated). ExecuteScript -> host_vfs ops 20..24 (eval in the page); page -> AS3 calls go through the plugin
   object's "CallFunction" method: rt_ppb_invoke(xml) calls PPP_Class_Deprecated::Call synchronously (see rt_host_call kind 2). */
static struct { u32 cls, data; } pobj[8]; static int npobj; static char *inv_res;
H(vd_createobject) { u32 id = 100 + npobj; if (npobj < 8) { pobj[npobj].cls = ARG(2); pobj[npobj].data = ARG(3); npobj++; } lg("scripting CreateObject cls=%x data=%x -> object %u", ARG(2), ARG(3), id); ret_var(ARG(0), 6, id); return 1; }
H(ei_exec) {
  u32 sr = ARG(0), exc = ARG(6); const char *sc = ARG(2) == V_STRING ? vars[ARG(4) % 256].s : ""; static int nl; if (nl < 40) { nl++; lg("ExecuteScript(%.600s)", sc); }
  int t = host_vfs(20, (int)(long)sc, 0, 0);   /* eval; result type: 0 undefined 1 null 2 bool 3 int 4 double 5 string 6 exception (string) */
  if (t == 2 || t == 3) ret_var(sr, t == 2 ? V_BOOL : V_INT, (u32)host_vfs(22, 0, 0, 0));
  else if (t == 4) { double d = 0; host_vfs(24, (int)(long)&d, 0, 0); ST32(sr, V_DOUBLE); ST32(sr + 4, 0); memcpy((void *)(unsigned long)(sr + 8), &d, 8); eax = sr; }
  else if (t == 5 || t == 6) { int n = host_vfs(23, 0, 0, 0); char *b = malloc(n + 1); host_vfs(21, (int)(long)b, n + 1, 0); b[n] = 0; u32 id = new_str(b, n); free(b);
    if (t == 5) ret_var(sr, V_STRING, id); else { if (exc) { ST32(exc, V_STRING); ST32(exc + 4, 0); ST32(exc + 8, id); ST32(exc + 12, 0); } ret_var(sr, V_UNDEF, 0); } }
  else ret_var(sr, t == 1 ? V_NULL : V_UNDEF, 0);
  return 1; }
static int names_dirty, names_ver; static char *names_buf;
H(vd_isinst) { names_dirty = 1; u32 id = ARG(2); int ok = ARG(0) == 6 && id >= 100 && id - 100 < (u32)npobj && pobj[id - 100].cls == ARG(4); if (ok && ARG(5)) ST32(ARG(5), pobj[id - 100].data); eax = ok; return 0; }
H(ei_owner) { ret_var(ARG(0), 6, 1); return 1; }
/* AS3 addCallback registers into the plugin object itself (Flash calls IsInstanceOf on it; GetAllPropertyNames lists nothing), like in Chrome the page can only probe it with HasMethod(name).
   The host therefore passes candidate identifiers (strings found in the SWF, rt_ppb_set_cands) and after each registration signal names_refresh() keeps those the object answers HasMethod for. Runs at the end of a pump on the guest stack. */
static char *cands; static u32 np_exc[4];
void rt_ppb_set_cands(const char *s) { free(cands); cands = strdup(s); names_dirty = 1; }
static void names_refresh(void) {
  names_dirty = 0; if (!npobj || !cands) return;
  size_t cap = strlen(cands) + 64, n = 0; free(names_buf); names_buf = malloc(cap); names_buf[0] = 0;
  for (char *p = cands; *p; ) { char *e = strchr(p, '\n'); size_t l = e ? (size_t)(e - p) : strlen(p); if (l) {
      u32 id = new_str(p, l), sv = esp; memset(np_exc, 0, sizeof np_exc);
      esp -= 4; ST32(esp, (u32)(unsigned long)np_exc); esp -= 4; ST32(esp, 0); esp -= 4; ST32(esp, id); esp -= 4; ST32(esp, 0); esp -= 4; ST32(esp, V_STRING); esp -= 4; ST32(esp, pobj[0].data); esp -= 4; ST32(esp, 0);
      call_ind(LD32(pobj[0].cls + 4)); esp = sv;
      if (eax & 0xff) n += snprintf(names_buf + n, cap - n, "%s\n", vars[id].s); }
    if (!e) break; p = e + 1; }
  names_ver++; lg("ExternalInterface: plugin object methods: %.300s", names_buf);
}
static int names_dirty_p(void) { return names_dirty; }
int rt_ppb_names_ver(void) { return names_ver; }
const char *rt_ppb_names(void) { return names_buf ? names_buf : ""; }
static const char *invoke_run(const char *xml) {
  if (!npobj) return 0;
  u32 sx = (u32)(unsigned long)aligned_alloc(16, 1 << 18), base = sx + (1 << 18) - 256, argv = base, exc = base + 16, sret = base + 32;
  memset((void *)(unsigned long)base, 0, 64);
  u32 nm = new_str("CallFunction", 12), ax = new_str(xml, strlen(xml));
  ST32(argv, V_STRING); ST32(argv + 8, ax);
  esp = base - 64;
  u32 w[10] = { 0, sret, pobj[0].data, V_STRING, 0, nm, 0, 1, argv, exc };   /* retaddr, sret, object, method_name (PP_Var: type, pad, value lo/hi), argc, argv, exception */
  for (int i = 9; i >= 0; i--) { if (i == 6) { esp -= 4; ST32(esp, 0); continue; } esp -= 4; ST32(esp, w[i]); }
  call_ind(LD32(pobj[0].cls + 24));
  free(inv_res); inv_res = 0;
  if (LD32(sret) == V_STRING) inv_res = strdup(vars[LD32(sret + 8) % 256].s);
  free((void *)(unsigned long)sx); return inv_res;
}
const char *rt_ppb_invoke_run(const char *xml) { return invoke_run(xml); }
/* page -> AS3: element.CallFunction(xml) -> the plugin's scriptable object; returns the response string (malloc'd, valid until the next call) or 0 */
u32 rt_host_call(int kind, u32 fn, int nargs, u32 a0, u32 a1, u32 a2, u32 a3);
const char *rt_ppb_invoke(const char *xml) { u32 sv[8] = { eax, ecx, edx, ebx, esp, ebp, esi, edi }; const char *r = (const char *)(unsigned long)rt_host_call(2, (u32)(unsigned long)xml, 0, 0, 0, 0, 0);
  eax = sv[0]; ecx = sv[1]; edx = sv[2]; ebx = sv[3]; esp = sv[4]; ebp = sv[5]; esi = sv[6]; edi = sv[7]; return r; }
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
static int ci_eq(const char *a, const char *b) { for (; *a && *b; a++, b++) { char x = *a, y = *b; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; if (x != y) return 0; } return *a == *b; }
/* CSS font for the host. Arial/Helvetica/_sans, Times/_serif and Courier/_typewriter (and the Liberation names) map first to the bundled metric-compatible
   Liberation families registered by web/player.js loadFonts (FWSans/FWSerif/FWMono), so layout is the same on every OS (Session 48); other names are
   tried first and fall back to the bundled family of the requested generic family. letter_spacing/word_spacing (description +36/+40, px) go in a
   "\x01letter,word\x01" prefix that hostFont applies (BrowserFont has no other letter-spacing channel; Flash's TextFormat.letterSpacing arrives here). */
static const char *font_css(struct res *f) {
  static char css[760]; static const char *gen[] = {"sans-serif", "serif", "sans-serif", "monospace"}, *fwg[] = {"FWSans", "FWSerif", "FWSans", "FWMono"};
  static const char *sans[] = {"arial", "helvetica", "_sans", "liberation sans", "arimo", 0}, *serif[] = {"times new roman", "times", "_serif", "liberation serif", "tinos", 0}, *mono[] = {"courier new", "courier", "_typewriter", "liberation mono", "cousine", 0};
  const char *fw = 0; int k;
  for (k = 0; sans[k]; k++) if (ci_eq(f->url, sans[k])) fw = "FWSans";
  for (k = 0; serif[k]; k++) if (ci_eq(f->url, serif[k])) fw = "FWSerif";
  for (k = 0; mono[k]; k++) if (ci_eq(f->url, mono[k])) fw = "FWMono";
  char pre[40] = ""; if (f->ev[5] || f->ev[6]) snprintf(pre, sizeof pre, "\x01%d,%d\x01", f->ev[5], f->ev[6]);
  if (fw) snprintf(css, sizeof css, "%s%s%d %dpx %s, \"%s\", %s", pre, f->ev[3] ? "italic " : "", (f->ev[2] + 1) * 100, f->ev[1] ? f->ev[1] : 12, fw, f->url, gen[f->ev[0] & 3]);
  else snprintf(css, sizeof css, "%s%s%d %dpx \"%s\", %s, %s", pre, f->ev[3] ? "italic " : "", (f->ev[2] + 1) * 100, f->ev[1] ? f->ev[1] : 12, f->url, fwg[f->ev[0] & 3], gen[f->ev[0] & 3]);
  return css; }
H(bf_families) { static const char fam[] = "Arial\0Courier New\0Times New Roman\0Verdana\0Georgia\0Helvetica\0Tahoma\0Trebuchet MS\0Comic Sans MS\0Impact\0Lucida Console\0Times\0Courier\0DejaVu Sans\0Liberation Sans";
  ret_var(ARG(0), V_STRING, new_str(fam, sizeof fam - 1)); return 1; }
H(bf_create) { u32 d = ARG(1); u32 r = res_new(R_FONT, ARG(0)); struct res *f = R(r);
  snprintf(f->url, sizeof f->url, "%s", var_cstr(LD32(d), LD32(d + 8))); f->ev[0] = LD32(d + 16); f->ev[1] = LD32(d + 20); f->ev[2] = LD32(d + 24); f->ev[3] = LD32(d + 28); f->ev[4] = LD32(d + 32); f->ev[5] = LD32(d + 36); f->ev[6] = LD32(d + 40);
  eax = r; return 0; }
H(bf_is) { eax = R(ARG(0))->type == R_FONT; return 0; }
static void bf_metrics(struct res *f, int *m) { m[0] = m[1] = m[2] = m[3] = m[4] = 0; if (host_font(1, font_css(f), "", (u32)(unsigned long)m, 0) < 0) { int s = f->ev[1] ? f->ev[1] : 12; m[1] = s * 9 / 10; m[2] = s - m[1] + 1; m[0] = m[3] = m[1] + m[2]; m[4] = s / 2; } }
H(bf_describe) { struct res *f = R(ARG(0)); if (f->type != R_FONT) { eax = 0; return 0; } u32 d = ARG(1), m = ARG(2);
  if (d) { ret_var(d, V_STRING, new_str(f->url, strlen(f->url))); ST32(d + 16, f->ev[0]); ST32(d + 20, f->ev[1]); ST32(d + 24, f->ev[2]); ST32(d + 28, f->ev[3]); ST32(d + 32, f->ev[4]); ST32(d + 36, f->ev[5]); ST32(d + 40, f->ev[6]); ST32(d + 44, 0); }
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



/* ---- PPB_Flash_Menu;0.2 (Flash's own right-click menu): Create deep-copies the PP_Flash_Menu tree into a JSON string kept in the resource; Show hands it to the host (host_vfs op 6) and completes
   later through rt_ppb_menu_done(ok,id) (host picked an item -> *selected_id = id, callback PP_OK; cancelled -> PP_ERROR_USERCANCEL). PPB_Flash::Navigate (Global Settings, About) -> host_vfs op 7 (open URL in a new tab). ---- */
struct jb { char *p; u32 n, cap; };
static void jb_put(struct jb *b, const char *s, u32 l) { if (b->n + l + 1 > b->cap) { b->cap = (b->n + l + 1) * 2 + 256; b->p = realloc(b->p, b->cap); } memcpy(b->p + b->n, s, l); b->n += l; b->p[b->n] = 0; }
static void jb_str(struct jb *b, const char *s) { jb_put(b, "\"", 1); for (; s && *s; s++) { unsigned char c = *s; char t[8]; if (c == '"' || c == '\\') { t[0] = '\\'; t[1] = c; jb_put(b, t, 2); } else if (c < 0x20) { int l = snprintf(t, sizeof t, "\\u%04x", c); jb_put(b, t, l); } else jb_put(b, (char *)&c, 1); } jb_put(b, "\"", 1); }
static void menu_json(struct jb *b, u32 m, int depth) {
  jb_put(b, "[", 1); u32 n = m ? LD32(m) : 0, it = m ? LD32(m + 4) : 0; if (n > 512 || depth > 6) n = 0;
  for (u32 i = 0; i < n; i++) { u32 a = it + 24 * i; char t[96]; snprintf(t, sizeof t, "%s{\"type\":%u,\"id\":%d,\"enabled\":%d,\"checked\":%d,\"name\":", i ? "," : "", LD32(a), (int)LD32(a + 8), LD32(a + 12) & 1, LD32(a + 16) & 1); jb_put(b, t, strlen(t));
    jb_str(b, LD32(a + 4) ? (const char *)(unsigned long)LD32(a + 4) : ""); if (LD32(a) == 3) { jb_put(b, ",\"sub\":", 7); menu_json(b, LD32(a + 20), depth + 1); } jb_put(b, "}", 1); }
  jb_put(b, "]", 1); }
H(fm_create) { u32 r = res_new(R_FMENU, ARG(0)); struct jb b = {0, 0, 0}; menu_json(&b, ARG(1), 0); R(r)->data = (unsigned char *)b.p; R(r)->size = b.n; lg("Flash_Menu Create %s", b.p); eax = r; return 0; }
H(fm_is) { eax = R(ARG(0))->type == R_FMENU; return 0; }
static struct { u32 sel, func, user; int busy, done, res; } fmpend;
H(fm_show) { struct res *r = R(ARG(0)); if (r->type != R_FMENU || !ARG(3)) { eax = (u32)-2; return 0; }
  if (fmpend.busy) { eax = (u32)-40; return 0; }   /* a menu is already open */
  fmpend.sel = ARG(2); fmpend.func = ARG(3); fmpend.user = ARG(4); fmpend.busy = 1; int x = ARG(1) ? (int)LD32(ARG(1)) : 0, y = ARG(1) ? (int)LD32(ARG(1) + 4) : 0;
  lg("Flash_Menu Show at %d,%d", x, y); host_vfs(6, (int)(long)r->data, (int)r->size, ((x & 0xffff) | (y << 16))); eax = (u32)-1; return 0; }
void rt_ppb_menu_done(int ok, int id) { if (!fmpend.busy) return; if (ok && fmpend.sel) ST32(fmpend.sel, (u32)id); fmpend.res = ok ? 0 : -40; fmpend.done = 1; }   /* the callback is run by fml_run (nested loop) or rt_ppb_pump */
static int fm_complete(void) { if (!fmpend.done) return 0; fmpend.done = 0; fmpend.busy = 0; esp -= 4; ST32(esp, (u32)fmpend.res); esp -= 4; ST32(esp, fmpend.user); esp -= 4; ST32(esp, 0); call_ind(fmpend.func); esp += 8; return 1; }
H(fl_navigate) { struct res *r = R(ARG(0)); const char *t = (const char *)(unsigned long)ARG(1); struct nrq *q = r->x; lg("Flash Navigate url=%s target=%s method=%s body=%u hdr=[%.200s]", r->url, t ? t : "", q ? q->method : "", q ? q->blen : 0, q && q->hdr ? q->hdr : "");
  u32 sp[6] = {(u32)(unsigned long)r->url, (u32)(unsigned long)(q ? q->method : ""), (u32)(unsigned long)(q ? q->hdr : 0), (u32)(unsigned long)(q ? q->body : 0), q ? q->blen : 0, (u32)(unsigned long)(t ? t : "")};
  host_vfs(17, (int)(long)sp, 0, 0); eax = 0; return 0; }

/* PPB_Flash_MessageLoop;0.1: Flash runs a nested loop on the main thread while its menu is up (Create, Show(cb), Run, cb -> Quit). Run keeps running the main queue and yields to the host until Quit. */
H(fml_create) { eax = res_new(R_FLOOP, ARG(0)); return 0; }
H(fml_is) { eax = R(ARG(0))->type == R_FLOOP; return 0; }
H(fml_run) { struct res *l = R(ARG(0)); if (l->type != R_FLOOP) { eax = (u32)-2; return 0; }
  for (long g = 0; g < 100000000 && !l->playing; g++) { if (fm_complete()) continue; if (fmpend.busy) rt_sleep_ms(2); else if (!pump_loop(0)) rt_sleep_ms(2); }
  eax = 0; return 0; }
H(fml_quit) { R(ARG(0))->playing = 1; eax = 0; return 0; }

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
  {"PPB_View", "GetDeviceScale", view_scale}, {"PPB_View", "GetCSSScale", view_cssscale}, {"PPB_View", "GetScrollOffset", view_point},
  {"PPB_MessageLoop", "Create", loop_create}, {"PPB_MessageLoop", "GetForMainThread", loop_main}, {"PPB_MessageLoop", "GetCurrent", loop_main},
  {"PPB_MessageLoop", "Run", loop_run}, {"PPB_MessageLoop", "PostWork", loop_post}, {"PPB_MessageLoop", "PostQuit", loop_quit},
  {"PPB_Flash", "GetLocalTimeZoneOffset", flash_tz}, {"PPB_Flash", "GetCommandLineArgs", flash_args}, {"PPB_Flash", "GetProxyForURL", flash_noproxy},
  {"PPB_Flash", "GetSetting", flash_getsetting}, {"PPB_Flash", "IsRectTopmost", h_ret1}, {"PPB_Flash", "Navigate", fl_navigate},
  {"PPB_Flash_MessageLoop", "Create", fml_create}, {"PPB_Flash_MessageLoop", "IsFlashMessageLoop", fml_is}, {"PPB_Flash_MessageLoop", "Run", fml_run}, {"PPB_Flash_MessageLoop", "Quit", fml_quit},
  {"PPB_Flash_Menu", "Create", fm_create}, {"PPB_Flash_Menu", "IsFlashMenu", fm_is}, {"PPB_Flash_Menu", "Show", fm_show}, {"PPB_Flash", "SetCrashData", h_ret1},
  {"PPB_Flash_File_ModuleLocal", "CreateThreadAdapterForInstance", h_ret1}, {"PPB_Flash_File_ModuleLocal", "OpenFile", flfile_open}, {"PPB_Flash_File_ModuleLocal", "QueryFile", flfile_query},
  {"PPB_Flash_File_ModuleLocal", "RenameFile", flfile_rename}, {"PPB_Flash_File_ModuleLocal", "DeleteFileOrDir", flfile_delete}, {"PPB_Flash_File_ModuleLocal", "CreateDir", flfile_mkdir},
  {"PPB_Flash_File_ModuleLocal", "GetDirContents", flfile_dir}, {"PPB_Flash_File_ModuleLocal", "FreeDirContents", flfile_freedir}, {"PPB_Flash_File_ModuleLocal", "CreateTemporaryFile", flfile_fail},
  {"PPB_Console", "Log", console_log},
  {"PPB_URLRequestInfo", "Create", req_create}, {"PPB_URLRequestInfo", "SetProperty", req_setprop}, {"PPB_URLRequestInfo", "IsURLRequestInfo", h_ret1},
  {"PPB_URLLoader", "Create", ldr_create}, {"PPB_URLLoader", "Open", ldr_open}, {"PPB_URLLoader", "GetResponseInfo", ldr_resp}, {"PPB_URLLoaderTrusted", "GrantUniversalAccess", h_ret0}, {"PPB_URLLoader", "ReadResponseBody", ldr_read},
  {"PPB_URLLoader", "GetDownloadProgress", ldr_progress}, {"PPB_URLLoader", "GetUploadProgress", ldr_upprogress}, {"PPB_URLLoader", "Close", ldr_close}, {"PPB_URLRequestInfo", "AppendDataToBody", req_appenddata}, {"PPB_URLRequestInfo", "AppendFileToBody", req_appendfile}, {"PPB_URLLoader", "IsURLLoader", h_ret1},
  {"PPB_URLResponseInfo", "GetProperty", resp_getprop}, {"PPB_URLResponseInfo", "IsURLResponseInfo", h_ret1},
  {"PPB_ImageData", "GetNativeImageDataFormat", img_fmt}, {"PPB_ImageData", "IsImageDataFormatSupported", h_ret1}, {"PPB_ImageData", "Create", img_create},
  {"PPB_ImageData", "Describe", img_describe}, {"PPB_ImageData", "Map", img_map}, {"PPB_ImageData", "IsImageData", h_ret1},
  {"PPB_Graphics2D", "Create", g2d_create}, {"PPB_Graphics2D", "Describe", g2d_describe}, {"PPB_Graphics2D", "PaintImageData", g2d_paint},
  {"PPB_Graphics2D", "ReplaceContents", g2d_replace}, {"PPB_Graphics2D", "Flush", g2d_flush}, {"PPB_Graphics2D", "IsGraphics2D", h_ret1},
  {"PPB_Graphics3D", "GetAttribMaxValue", g3d_maxval}, {"PPB_Graphics3D", "Create", g3d_create}, {"PPB_Graphics3D", "IsGraphics3D", h_ret1},
  {"PPB_Graphics3D", "ResizeBuffers", g3d_resize}, {"PPB_Graphics3D", "SwapBuffers", g3d_swap},
  {"PPB_URLUtil(Dev)", "GetDocumentURL", url_doc}, {"PPB_URLUtil(Dev)", "GetPluginInstanceURL", url_plugin}, {"PPB_Crypto(Dev)", "GetRandomBytes", crypto_rand},
  {"PPB_FlashFullscreen", "GetScreenSize", fs_screen}, {"PPB_FlashFullscreen", "IsFullscreen", h_ret0},
  {"PPB_Var(Deprecated)", "GetProperty", vd_getprop}, {"PPB_Var(Deprecated)", "CreateObject", vd_createobject}, {"PPB_Var(Deprecated)", "IsInstanceOf", vd_isinst}, {"PPB_Instance_Private", "ExecuteScript", ei_exec}, {"PPB_Instance_Private", "GetOwnerElementObject", ei_owner}, {"PPB_Instance_Private", "GetWindowObject", win_get},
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

/* ---- LocalConnection bridge between player instances (Sessions 50, 51). Flash's LocalConnection transport (flash/platform/pepper/pep_localconnection.cpp) is a channel object (this)
 * with a stream at this+0x1c whose [stream+4] is a 64 KB "shared memory" segment: message slot (+8 timestamp, +0xc length, +0x10 AMF "domain:name", origin, method, args) and a registry of
 * connection names at +0xa010 ("name\0::<scope>\0::<flag>\0" entries, double NUL end). The segment is private to the plugin (no shmget), so two players do not see each other. Lifted methods
 * (tools/lcpatch.py): Write 0x8cb0fb0 (this,buf,len,t,a,b): fails with 2 ("error" StatusEvent) when the registry lacks the name or the lookup result != a; Read 0x8cb0f30; Poll 0x8cb0f64 (every
 * idle tick); Done 0x8cb0f8a (message consumed -> the sender sees "status"); lookup 0x842e780. Bridge:
 *  - registry: Poll copies a changed registry of this player to the host (host_vfs 27); the host merges the registries of the other players and hands them back (rt_lc_in kind 5, lc_rem);
 *    the lookup hook (rt_lc_lk) answers from lc_rem, so a Write for a name that is connected in another player passes the sender's check;
 *  - Write: the message is also broadcast (host_vfs 25); other players inject it with Write on whichever of their channels accepts it (the registry must hold the name with the same scope);
 *  - when the injected Write was accepted and the receiving connection consumed it (Done) the host acks the sender (host_vfs 26, kind 4) and the sender's channel runs Done, so the status is "status";
 *    an unmatched message gets no ack and is dropped by the sender's own stale-message timeout (-> "error"). */
static int lc_dbg;
static u32 lc_chan[4], lc_nch, lc_wchan, lc_inj, lc_ackpend;
static u8 lc_mine[4][0x5c10]; static u32 lc_minen[4];
static u8 lc_rem[0x8000];
static void lc_dump(const char *tag, u32 sp) {
  if (!lc_dbg) return; u32 th = LD32(sp + 4), st = th + 0x1c, seg = LD32(st + 4);
  lg("LC %s inj=%u this=%x seg=%x t=%u len=%u", tag, lc_inj, th, seg, seg ? LD32(seg + 8) : 0, seg ? LD32(seg + 12) : 0);
}
void rt_lc_read(u32 sp) { lc_dump("read", sp); }
void rt_lc_wr(u32 sp) {
  u32 len = LD32(sp + 12); lc_dump("write", sp); if (lc_inj || !len || len > 0x8000) return; lc_wchan = LD32(sp + 4);
  u8 *b = malloc(len + 12); if (!b) return; ST32((u32)(unsigned long)b, LD32(sp + 16)); ST32((u32)(unsigned long)b + 4, LD32(sp + 20)); ST32((u32)(unsigned long)b + 8, LD32(sp + 24));
  memcpy(b + 12, (void *)(unsigned long)LD32(sp + 8), len); host_vfs(25, (int)(long)b, (int)(len + 12), 0); free(b); }
/* registry snapshot of this channel's segment (up to the double NUL), sent to the host when it changed */
void rt_lc_poll(u32 sp) {
  u32 th = LD32(sp + 4), seg = LD32(th + 0x20), k; for (k = 0; k < lc_nch; k++) if (lc_chan[k] == th) break;
  if (k == lc_nch) { if (k == 4) return; lc_chan[lc_nch++] = th; lc_minen[k] = 0xffffffffu; }
  if (!seg) return; u32 n = 0; const u8 *r = (const u8 *)(unsigned long)(seg + 0xa010);
  while (n < 0x5c00 && !(r[n] == 0 && r[n + 1] == 0)) n++;
  n += 2;   /* include the double NUL terminator */
  if (n != lc_minen[k] || memcmp(lc_mine[k], r, n)) { memcpy(lc_mine[k], r, n); lc_minen[k] = n; host_vfs(27, (int)(long)lc_mine[k], (int)n, (int)k); }
}
void rt_lc_done(u32 sp) { lc_dump("done", sp); if (!lc_inj && lc_ackpend) { lc_ackpend = 0; host_vfs(26, 0, 0, 0); } }
/* lookup override: scope digit of a name registered in another player (0 = not remote) */
u32 rt_lc_lk(u32 sp) {
  const char *nm = (const char *)(unsigned long)LD32(sp + 8); if (!nm || !*nm || !lc_rem[0]) return 0;
  for (const char *p = (const char *)lc_rem; *p; p += strlen(p) + 1) {
    if (p[0] == ':' && p[1] == ':') continue;
    const char *a = p + strlen(p) + 1;
    if (!strcmp(p, nm) && a[0] == ':' && a[1] == ':' && a[2]) return (u32)(a[2] - '0') ? (u32)(a[2] - '0') : 1;
  }
  return 0;
}
static void lc_call(u32 fn, int n, u32 *a) { for (int i = n - 1; i >= 0; i--) { esp -= 4; ST32(esp, a[i]); } esp -= 4; ST32(esp, 0); call_ind(fn); }
/* host -> guest, on a fresh stack (rt_host_call): kind 3 injected message (p: t,a,b + AMF), 4 ack for our last Write, 5 merged registries of the other players (p, n bytes, double-NUL ended) */
u32 rt_lc_run(int kind, u32 p, u32 n) {
  if (kind == 5) { if (n > sizeof lc_rem - 2) n = sizeof lc_rem - 2; memcpy(lc_rem, (void *)(unsigned long)p, n); lc_rem[n] = lc_rem[n + 1] = 0; return 1; }
  if (kind == 4) { if (!lc_wchan) return 0; u32 b[1] = { lc_wchan + 0x1c }; lc_inj = 1; lc_call(0x842e80e, 1, b); lc_inj = 0; return eax; }   /* stream Done: clears the slot, the sender sees consumption */
  if (kind == 3 && n > 12) for (u32 k = 0; k < lc_nch; k++) {
    u32 a[6] = { lc_chan[k], p + 12, n - 12, LD32(p), LD32(p + 4), LD32(p + 8) }; lc_inj = 1; lc_call(0x8cb0fb0, 6, a); lc_inj = 0;
    if ((eax & 0xff) == 1) { lc_ackpend = 1; return 1; } }   /* accepted by this player: its Done will ack */
  return 0;
}
u32 rt_lc_in(u32 kind, u32 p, u32 n) { u32 sv[8] = { eax, ecx, edx, ebx, esp, ebp, esi, edi }; u32 r = rt_host_call((int)kind, p, n, 0, 0, 0, 0);
  eax = sv[0]; ecx = sv[1]; edx = sv[2]; ebx = sv[3]; esp = sv[4]; ebp = sv[5]; esi = sv[6]; edi = sv[7]; return r; }

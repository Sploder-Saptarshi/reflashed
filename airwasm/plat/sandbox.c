// Movies as the browser Flash Player sees them. AIR packages our movie as the app's own SWF, app:/<name>, which puts
// it in AIR's "application" sandbox, with AIR's storage folder and app:/ as its address. Flash Player puts a web
// page's SWF in the "remote" sandbox of its site, files its SharedObjects by site and SWF path, and reports its URL.
// SecurityContextTable::GetContextForURLCore (renamed by tools/air/irpatch.txt, SecurityContext) is where every
// security context gets its URL: an app:/ URL is changed in place to the web address it stands for (airhost.js
// host_map_url), so the realm ("remote"), the domain, relative URLs, policy files and the SharedObject folder
// (#SharedObjects/<random>/<host>/<swf path>/<name>.sol) follow Flash Player's rules from the real address.
//
// loaderInfo.url / loaderURL as in the browser Flash Player. Our movies are packaged as the AIR app's SWF, so AIR
// names them app:/<name>; the browser player gives the address the SWF came from (sitelocks test it). AIR's two
// getters are renamed by tools/air/irpatch.txt (LoaderInfoGlue); these call them and turn an app:/ address into the
// web address (airhost.js host_map_url: the page's SWF URL for the main movie, other files relative to it).
// The sandbox itself (Security.sandboxType "remote" instead of "application") is an irpatch of SecurityContext.
#include <stdint.h>
static int pre(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
void *air_orig_get_url(void *self);
void *air_orig_get_loaderURL(void *self);
int host_map_url(const char *p, int n, char *out, int cap);
void *_ZN7avmplus12StUTF8StringC1EPNS_6StringE(void *st, void *s);   // (ARM C++ ABI: constructors and destructors return this)
void *_ZN7avmplus12StUTF8StringD1Ev(void *st);
void *_ZN7avmplus7AvmCore13newStringUTF8EPKcib(void *core, const char *s, int len, _Bool strict);
// ScriptObject: vtable at 8; VTable: traits at 20; Traits: core at 4 (AIR's armv7 layouts, $W/layout/map.json)
static void *core_of(void *obj) { return *(void **)(*(char **)(*(char **)((char *)obj + 8) + 20) + 4); }
static void *map(void *self, void *s) {
  if (!s) return s;
  struct { char *p; int n; } st;
  _ZN7avmplus12StUTF8StringC1EPNS_6StringE(&st, s);
  void *r = s;
  if (st.n >= 5 && st.p[0] == 'a' && st.p[1] == 'p' && st.p[2] == 'p' && st.p[3] == ':' && st.p[4] == '/') {
    static char buf[4096];
    int n = host_map_url(st.p, st.n, buf, sizeof buf);
    if (n > 0 && n < (int)sizeof buf) r = _ZN7avmplus7AvmCore13newStringUTF8EPKcib(core_of(self), buf, n, 0);
  }
  _ZN7avmplus12StUTF8StringD1Ev(&st);
  return r;
}
void *_ZN7avmplus16LoaderInfoObject7get_urlEv(void *self) { return map(self, air_orig_get_url(self)); }
void *_ZN7avmplus16LoaderInfoObject13get_loaderURLEv(void *self) { return map(self, air_orig_get_loaderURL(self)); }

int air_orig_GetContextForURLCore(void *t, void *url, int a, _Bool b, _Bool c, int opt, int sp, _Bool d, int dl, _Bool e);
void _ZN13UrlResolution3SetEPKcPKS_b(void *u, const char *s, const void *base, _Bool f);
int _ZN20SecurityContextTable20GetContextForURLCoreER13UrlResolutionibb19SecurityLocalOptionN4MMgc5GCAPI5GCRefI12ScriptPlayerEEbNS5_I11DisplayListEEb(
    void *t, void *url, int a, _Bool b, _Bool c, int opt, int sp, _Bool d, int dl, _Bool e) {
  const char *u = url ? *(const char **)url : 0;   // UrlResolution: its URL text first
  if (u && pre(u, "app:/")) {
    static char buf[4096];
    int n = host_map_url(u, slen(u), buf, sizeof buf);
    if (n > 0 && n < (int)sizeof buf && !pre(buf, "app:")) _ZN13UrlResolution3SetEPKcPKS_b(url, buf, 0, 0);
  }
  return air_orig_GetContextForURLCore(t, url, a, b, c, opt, sp, d, dl, e);
}

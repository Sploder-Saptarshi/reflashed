// loaderInfo.url / loaderURL as in the browser Flash Player. Our movies are packaged as the AIR app's SWF, so AIR
// names them app:/<name>; the browser player gives the address the SWF came from (sitelocks test it). AIR's two
// getters are renamed by tools/air/irpatch.txt (LoaderInfoGlue); these call them and turn an app:/ address into the
// web address (airhost.js host_map_url: the page's SWF URL for the main movie, other files relative to it).
// The sandbox itself (Security.sandboxType "remote" instead of "application") is an irpatch of SecurityContext.
#include <stdint.h>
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

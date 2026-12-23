// Movies as the browser Flash Player sees them. AIR packages our movie as the app's own SWF, app:/<name>,
// which puts it in AIR's "application" sandbox, with AIR's storage folder and app:/ as its address. Flash
// Player puts a web page's SWF in the "remote" sandbox of its site, files its SharedObjects by site and SWF
// path, and reports its URL. SecurityContextTable::GetContextForURLCore (renamed by
// native/retarget/ir-patches.txt, SecurityContext) is where every security context gets its URL: an app:/
// URL is changed in place to the web address it stands for (src/player/host/files/app-bundle.ts
// host_map_url), so the realm ("remote"), the domain, relative URLs, policy files and the SharedObject folder
// (#SharedObjects/<random>/<host>/<swf path>/<name>.sol) follow Flash Player's rules from the real address.
//
// loaderInfo.url / loaderURL as in the browser Flash Player. Our movies are packaged as the AIR app's SWF, so
// AIR names them app:/<name>; the browser player gives the address the SWF came from (sitelocks test it).
// AIR's two getters are renamed by native/retarget/ir-patches.txt (LoaderInfoGlue); these call them and
// turn an app:/ address into the web address (src/player/host/files/app-bundle.ts host_map_url: the page's
// SWF URL for the main movie, other files relative to it). The sandbox itself (Security.sandboxType "remote"
// instead of "application") is a patch of SecurityContext in native/retarget/ir-patches.txt.
#include <stdint.h>
#include "../../air-names.h"

static int pre(const char *s, const char *p) {
  while (*p) {
    if (*s++ != *p++) {
      return 0;
    }
  }
  return 1;
}

static int slen(const char *s) {
  int n = 0;
  while (s[n]) {
    n++;
  }
  return n;
}

void *air_orig_get_url(void *self);
void *air_orig_get_loaderURL(void *self);
int host_map_url(const char *p, int n, char *out, int cap);
// (ARM C++ ABI: constructors and destructors return this)
void *StUTF8String_construct(void *st, void *s);
void *StUTF8String_destroy(void *st);
void *AvmCore_newStringUTF8(void *core, const char *s, int len, _Bool strict);

// ScriptObject: vtable at 8; VTable: traits at 20; Traits: core at 4 (AIR's armv7 layouts,
// $W/facts/layouts/map.json)
static void *core_of(void *obj) {
  return *(void **)(*(char **)(*(char **)((char *)obj + 8) + 20) + 4);
}

static void *map(void *self, void *s) {
  if (!s) {
    return s;
  }

  struct {
    char *p;
    int n;
  } st;

  StUTF8String_construct(&st, s);
  void *r = s;
  if (st.n >= 5 && st.p[0] == 'a' && st.p[1] == 'p' && st.p[2] == 'p' && st.p[3] == ':' && st.p[4] == '/') {
    static char buf[4096];
    int n = host_map_url(st.p, st.n, buf, sizeof buf);
    if (n > 0 && n < (int)sizeof buf) {
      r = AvmCore_newStringUTF8(core_of(self), buf, n, 0);
    }
  }
  StUTF8String_destroy(&st);
  return r;
}

void *LoaderInfoObject_get_url(void *self) {
  return map(self, air_orig_get_url(self));
}

void *LoaderInfoObject_get_loaderURL(void *self) {
  return map(self, air_orig_get_loaderURL(self));
}

int air_orig_GetContextForURLCore(void *t, void *url, int a, _Bool b, _Bool c, int opt, int sp, _Bool d,
                                  int dl, _Bool e);
void UrlResolution_Set(void *u, const char *s, const void *base, _Bool f);
// A file the visitor opened (its address is file:///<name>) is trusted, as every movie the standalone player
// opens: without that a movie with the "use network" bit has no local files and the others no network, and
// many refuse to start.
unsigned char *CoreGlobals_GetLocalEnforcement(void *globals);

int SecurityContextTable_GetContextForURLCore(void *t, void *url, int a, _Bool b, _Bool c, int opt, int sp,
                                              _Bool d, int dl, _Bool e) {
  const char *u = url ? *(const char **)url : 0;  // UrlResolution: its URL text first
  if (u && pre(u, "app:/")) {
    static char buf[4096];
    int n = host_map_url(u, slen(u), buf, sizeof buf);
    if (n > 0 && n < (int)sizeof buf && !pre(buf, "app:")) {
      UrlResolution_Set(url, buf, 0, 0);
      if (pre(buf, "file:")) {
        CoreGlobals_GetLocalEnforcement(*(void **)t)[0] = 0;
      }
    }
  }
  return air_orig_GetContextForURLCore(t, url, a, b, c, opt, sp, d, dl, e);
}

// The main movie's application domain. AIR sets the main SWF's DomainEnv (ScriptPlayer+1500) to the player's
// own, so its classes join flash.*'s domain and every ApplicationDomain made later (new ApplicationDomain(),
// a Loader's LoaderContext) inherits them: a loaded SWF that defines a class of the same name gets the main
// movie's instead (creator5_b21: VerifyError #1053, illegal override). Flash Player gives the main movie a
// domain of its own, a child of the system domain. PlayerAvmCore::GetToplevel has already made one (the
// security domain's, which ApplicationDomain.currentDomain returns) when Runtime::initCommon would replace it
// on the runtime's root player: that one is kept, and runtime::playContent's player, the one the movie runs
// in, gets it too (both writes go through here: native/retarget/ir-patches.txt, Runtime /
// CTContentPlayer).
void GC_WriteBarrier(const void *addr, const void *value);
static void *root_env;

void reflashed_root_domainenv(void **slot, void *env) {
  if (*slot) {
    if (!root_env) {
      root_env = *slot;
    }
    return;
  }
  GC_WriteBarrier(slot, root_env ? root_env : env);
}

// ActionScript API versions (native/retarget/ir-patches.txt, PlayerAvmCore). AIR's CorePlayer keeps the
// movie's version in the AIR series (AIR_3_3 for a SWF 16 movie). Its Flash Player twin is the FP version
// whose AIR equivalent it is (kApiVersionSeriesTransfer[f][0] == v: SWF_16 for AIR_3_3), or else the newest
// FP version before it. The VM's own version (VM_INTERNAL, the last) stays as it is.
extern const int kApiVersionSeriesTransfer[][2];
extern const unsigned kApiVersionSeriesMembership[];
int air_orig_getDefaultAPI(void *core);

int PlayerAvmCore_getDefaultAPI(void *core) {
  int v = air_orig_getDefaultAPI(core), f;
  if (!(kApiVersionSeriesMembership[v] & 1) || (kApiVersionSeriesMembership[v] & 2)) {
    return v;
  }
  for (f = v; f > 0; f--) {
    if ((kApiVersionSeriesMembership[f] & 2) && kApiVersionSeriesTransfer[f][0] == v) {
      return f;
    }
  }
  for (f = v; f > 0; f--) {
    if (kApiVersionSeriesMembership[f] & 2) {
      return f;
    }
  }
  return 0;
}

// Bug compatibility as in Flash Player: AIR's Runtime::initCommon gives the main movie's
// ScriptPlayer the latest BugCompatibility (34) for application content; Flash Player derives it from the
// SWF's version (ScriptPlayer::SwfBugCompatibility -> CalcBugCompatibilityVersion, lazily). ir-patches.txt
// points initCommon's two calls here, so the lazy path runs. E.g. gotoAndStop("") on a label-less clip throws
// #2109 only for SWF 11 and up.
void reflashed_init_bugcompat(void *player, int version) {
  (void)player;
  (void)version;
}

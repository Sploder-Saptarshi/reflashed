// Movies as the browser Flash Player sees them. AIR packages our movie as the app's own SWF, app:/<name>,
// which puts it in AIR's "application" sandbox, with AIR's storage folder and app:/ as its address. Flash
// Player puts a web page's SWF in the "remote" sandbox of its site, files its SharedObjects by site and SWF
// path, and reports its URL. SecurityContextTable::GetContextForURLCore (renamed by tools/air/irpatch.txt,
// SecurityContext) is where every security context gets its URL: an app:/ URL is changed in place to the web
// address it stands for (src/player/host/files.ts host_map_url), so the realm ("remote"), the domain,
// relative URLs, policy files and the SharedObject folder
// (#SharedObjects/<random>/<host>/<swf path>/<name>.sol) follow Flash Player's rules from the real address.
//
// loaderInfo.url / loaderURL as in the browser Flash Player. Our movies are packaged as the AIR app's SWF, so
// AIR names them app:/<name>; the browser player gives the address the SWF came from (sitelocks test it).
// AIR's two getters are renamed by tools/air/irpatch.txt (LoaderInfoGlue); these call them and turn an app:/
// address into the web address (src/player/host/files.ts host_map_url: the page's SWF URL for the main movie,
// other files relative to it). The sandbox itself (Security.sandboxType "remote" instead of "application") is
// an irpatch of SecurityContext.
#include <stdint.h>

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
void *_ZN7avmplus12StUTF8StringC1EPNS_6StringE(void *st, void *s);
void *_ZN7avmplus12StUTF8StringD1Ev(void *st);
void *_ZN7avmplus7AvmCore13newStringUTF8EPKcib(void *core, const char *s, int len, _Bool strict);

// ScriptObject: vtable at 8; VTable: traits at 20; Traits: core at 4 (AIR's armv7 layouts,
// $W/layout/map.json)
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

  _ZN7avmplus12StUTF8StringC1EPNS_6StringE(&st, s);
  void *r = s;
  if (st.n >= 5 && st.p[0] == 'a' && st.p[1] == 'p' && st.p[2] == 'p' && st.p[3] == ':' && st.p[4] == '/') {
    static char buf[4096];
    int n = host_map_url(st.p, st.n, buf, sizeof buf);
    if (n > 0 && n < (int)sizeof buf) {
      r = _ZN7avmplus7AvmCore13newStringUTF8EPKcib(core_of(self), buf, n, 0);
    }
  }
  _ZN7avmplus12StUTF8StringD1Ev(&st);
  return r;
}

void *_ZN7avmplus16LoaderInfoObject7get_urlEv(void *self) {
  return map(self, air_orig_get_url(self));
}

void *_ZN7avmplus16LoaderInfoObject13get_loaderURLEv(void *self) {
  return map(self, air_orig_get_loaderURL(self));
}

int air_orig_GetContextForURLCore(void *t, void *url, int a, _Bool b, _Bool c, int opt, int sp, _Bool d,
                                  int dl, _Bool e);
void _ZN13UrlResolution3SetEPKcPKS_b(void *u, const char *s, const void *base, _Bool f);
// A file the visitor opened (its address is file:///<name>) is trusted, as every movie the standalone player
// opens: without that a movie with the "use network" bit has no local files and the others no network, and
// many refuse to start.
unsigned char *_ZN11CoreGlobals19GetLocalEnforcementEv(void *globals);

int _ZN20SecurityContextTable20GetContextForURLCoreER13UrlResolutionibb19SecurityLocalOptionN4MMgc5GCAPI5GCRefI12ScriptPlayerEEbNS5_I11DisplayListEEb(
    void *t, void *url, int a, _Bool b, _Bool c, int opt, int sp, _Bool d, int dl, _Bool e) {
  const char *u = url ? *(const char **)url : 0;  // UrlResolution: its URL text first
  if (u && pre(u, "app:/")) {
    static char buf[4096];
    int n = host_map_url(u, slen(u), buf, sizeof buf);
    if (n > 0 && n < (int)sizeof buf && !pre(buf, "app:")) {
      _ZN13UrlResolution3SetEPKcPKS_b(url, buf, 0, 0);
      if (pre(buf, "file:")) {
        _ZN11CoreGlobals19GetLocalEnforcementEv(*(void **)t)[0] = 0;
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
// in, gets it too (both writes go through here: tools/air/irpatch.txt, Runtime / CTContentPlayer).
void _ZN4MMgc2GC12WriteBarrierEPKvS2_(const void *addr, const void *value);
static void *root_env;

void air_root_domainenv(void **slot, void *env) {
  if (*slot) {
    if (!root_env) {
      root_env = *slot;
    }
    return;
  }
  _ZN4MMgc2GC12WriteBarrierEPKvS2_(slot, root_env ? root_env : env);
}

// ActionScript API versions (tools/air/irpatch.txt, PlayerAvmCore). AIR's CorePlayer keeps the movie's
// version in the AIR series (AIR_3_3 for a SWF 16 movie). Its Flash Player twin is the FP version whose AIR
// equivalent it is (kApiVersionSeriesTransfer[f][0] == v: SWF_16 for AIR_3_3), or else the newest FP version
// before it. The VM's own version (VM_INTERNAL, the last) stays as it is.
extern const int _ZN7avmplus25kApiVersionSeriesTransferE[][2];
extern const unsigned _ZN7avmplus27kApiVersionSeriesMembershipE[];
int air_orig_getDefaultAPI(void *core);

int _ZN7avmplus13PlayerAvmCore13getDefaultAPIEv(void *core) {
  int v = air_orig_getDefaultAPI(core), f;
  if (!(_ZN7avmplus27kApiVersionSeriesMembershipE[v] & 1) ||
      (_ZN7avmplus27kApiVersionSeriesMembershipE[v] & 2)) {
    return v;
  }
  for (f = v; f > 0; f--) {
    if ((_ZN7avmplus27kApiVersionSeriesMembershipE[f] & 2) &&
        _ZN7avmplus25kApiVersionSeriesTransferE[f][0] == v) {
      return f;
    }
  }
  for (f = v; f > 0; f--) {
    if (_ZN7avmplus27kApiVersionSeriesMembershipE[f] & 2) {
      return f;
    }
  }
  return 0;
}

// Bug compatibility as in Flash Player (Session 77): AIR's Runtime::initCommon gives the main movie's
// ScriptPlayer the latest BugCompatibility (34) for application content; Flash Player derives it from the
// SWF's version (ScriptPlayer::SwfBugCompatibility -> CalcBugCompatibilityVersion, lazily). irpatch.txt
// points initCommon's two calls here, so the lazy path runs. E.g. gotoAndStop("") on a label-less clip throws
// #2109 only for SWF 11 and up.
void air_init_bugcompat(void *player, int version) {
  (void)player;
  (void)version;
}

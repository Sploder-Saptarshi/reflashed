// SharedObject storage limits as in the browser Flash Player. AIR runs the same SharedObject code as Flash Player
// but its SettingsManager::GetDiskUsageLimit always says "no limit" (-2) and its SharedObject::UpdateClient has the
// step that asks the user for more room taken out. Flash Player gives each site 100 KB unless the user allows more;
// a flush() that needs more returns "pending", shows the Local Storage request, and the answer comes as a netStatus
// event (SharedObject.Flush.Success / SharedObject.Flush.Failed).
//  - GetDiskUsageLimit (weakened in privacyui, tools/air/weaken.txt): the page's Local Storage setting for the movie's
//    site, in bytes, -2 for no limit, -1 when the user denied it (airhost.js host_storage_limit -> airsettings.js).
//  - UpdateClient (renamed by tools/air/irpatch.txt, sharedobject): AIR's returns 0 when the data does not fit;
//    the irpatch makes that case -1 ("pending", as Flash Player's) and reports the bytes needed and free
//    (air_so_need). Then the request gets an id in the SharedObject (Flash Player's field for it) and the page
//    asks the user (host_storage_request); its answer (air_storage_answer) goes to Flash Player's own
//    SharedObjectList::DiskUsageCallback, which writes the data and sends the netStatus event, or sends Failed.
#include <stdint.h>
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
int host_storage_limit(const char *url, int n);
int host_storage_request(int id, const char *url, int n, int need, int used);
void *_ZN15SecurityContext17GetIdentifyingUrlEv(void *ctx);
static char last_url[2048];
static int last_limit = -2, need_bytes, free_bytes;
int _ZN15SettingsManager17GetDiskUsageLimitEN4MMgc5GCAPI5GCRefI15SecurityContextEE(void *sm, int ctx) {
  (void)sm;
  const char *u = ctx ? *(const char **)_ZN15SecurityContext17GetIdentifyingUrlEv((void *)(uintptr_t)ctx) : 0;
  if (!u) return -2;
  int n = slen(u); if (n >= (int)sizeof last_url) n = sizeof last_url - 1;
  for (int i = 0; i < n; i++) last_url[i] = u[i]; last_url[n] = 0;
  return last_limit = host_storage_limit(last_url, n);
}
void air_so_need(int need, int avail) { need_bytes = need; free_bytes = avail; }
int air_orig_UpdateClient(void *so, _Bool f, double min, _Bool b);
void _ZN16SharedObjectList17DiskUsageCallbackEii(void *list, int id, int need);
#define SO_PLAYER 4        // SharedObject: CorePlayer*
#define SO_REQUEST 168     // SharedObject: the disk-usage request id DiskUsageCallback looks for
#define CP_SOLIST 2328     // CorePlayer: SharedObjectList*
static void *req_list;
static int req_need;
int _ZN12SharedObject12UpdateClientEbdb(void *so, _Bool f, double min, _Bool b) {
  int r = air_orig_UpdateClient(so, f, min, b);
  if (r == -1 && (!f || last_limit < 0)) return 0;   // as in Flash Player: no question unless the caller may ask, none when the user denied storage
  if (r == -1) {
    static int ids;
    int id = ++ids;
    *(int *)((char *)so + SO_REQUEST) = id;
    req_list = *(void **)(*(char **)((char *)so + SO_PLAYER) + CP_SOLIST);
    req_need = need_bytes;
    int used = last_limit >= 0 ? last_limit - free_bytes : 0;
    host_storage_request(id, last_url, slen(last_url), need_bytes, used < 0 ? 0 : used);
  }
  return r;
}
// the user's answer to request <id>: 1 allowed (the site's limit is already raised), 0 denied
void air_storage_answer(int id, int ok) {
  if (req_list) _ZN16SharedObjectList17DiskUsageCallbackEii(req_list, id, ok ? req_need : 0x7fffffff);
}

// ---- the Settings panel (SettingsManager). AIR's ShowSettings is empty; the page shows the panel (airsettings.js).
// Panels: -1 the last one, 0 privacy, 1 local storage, 2 microphone, 3 camera, 4 the Settings Manager's web page, 5 display.
void host_show_settings(int panel);
void _ZN15SettingsManager12ShowSettingsENS_6EPanelE(void *sm, int panel) { (void)sm; host_show_settings(panel); }   // AVM1's System.showSettings
_Bool _ZNK7avmplus6String12equalsLatin1EPKci(void *s, const char *t, int n);
void _ZN7avmplus14PlayerToplevel9checkNullEPvPKc(void *toplevel, void *p, const char *name);
void _ZN7avmplus13SecurityClass12showSettingsEPNS_6StringE(void *cls, void *panel) {
  static const struct { const char *name; int panel; } P[] = { { "default", -1 }, { "privacy", 0 }, { "localStorage", 1 }, { "microphone", 2 },
    { "camera", 3 }, { "display", 5 }, { "settingsManager", 4 } };
  _ZN7avmplus14PlayerToplevel9checkNullEPvPKc(*(void **)(*(char **)((char *)cls + 8) + 4), panel, "panel");
  for (unsigned i = 0; i < sizeof P / sizeof *P; i++)
    if (_ZNK7avmplus6String12equalsLatin1EPKci(panel, P[i].name, -1)) { host_show_settings(P[i].panel); return; }
}
// HandleSettingsDialog's part about local storage, for the movie's site (GetRootContext). check: the user changed the
// limit: when more is stored than it allows, everything the site stored goes. Returns the bytes in use.
#define CP_SPLAYER 428     // CorePlayer: ScriptPlayer*
#define ST_THREADOBJ 152   // ScriptThread: ThreadScriptObject*
#define SCO_CONTEXT 48     // ScriptObject: SecurityContext*
int _ZN12SharedObject25GetCurrentDomainDiskUsageEP10CorePlayerN4MMgc5GCAPI5GCRefI15SecurityContextEEPKc16EDiskUsageMedium(void *cp, int ctx, const char *path, int medium);
void _ZN16SharedObjectList15PurgeDomainDataEN4MMgc5GCAPI5GCRefI15SecurityContextEEPKc(void *list, int ctx, const char *path);
int air_storage_usage(char *cp, int check) {
  char *sp = *(char **)(cp + CP_SPLAYER), *to = sp ? *(char **)(sp + ST_THREADOBJ) : 0;
  int ctx = to ? *(int *)(to + SCO_CONTEXT) : 0; if (!ctx) return 0;
  int used = _ZN12SharedObject25GetCurrentDomainDiskUsageEP10CorePlayerN4MMgc5GCAPI5GCRefI15SecurityContextEEPKc16EDiskUsageMedium(cp, ctx, 0, 1);
  if (!check) return used;
  int limit = _ZN15SettingsManager17GetDiskUsageLimitEN4MMgc5GCAPI5GCRefI15SecurityContextEE(0, ctx);
  if (limit == -2 || used <= limit) return used;
  _ZN16SharedObjectList15PurgeDomainDataEN4MMgc5GCAPI5GCRefI15SecurityContextEEPKc(*(void **)(cp + CP_SOLIST), ctx, 0);
  return _ZN12SharedObject25GetCurrentDomainDiskUsageEP10CorePlayerN4MMgc5GCAPI5GCRefI15SecurityContextEEPKc16EDiskUsageMedium(cp, ctx, 0, 1);
}

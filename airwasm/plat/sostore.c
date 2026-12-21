// SharedObject storage limits as in the browser Flash Player. AIR runs the same SharedObject code as Flash Player
// but its SettingsManager::GetDiskUsageLimit always says "no limit" (-2) and its SharedObject::UpdateClient has the
// step that asks the user for more room taken out. Flash Player gives each site 100 KB unless the user allows more;
// a flush() that needs more returns "pending", shows the Local Storage request, and the answer comes as a netStatus
// event (SharedObject.Flush.Success / SharedObject.Flush.Failed).
//  - GetDiskUsageLimit (weakened in privacyui, tools/air/weaken.txt): the page's Local Storage setting for the movie's
//    site, in bytes, -2 for no limit (airhost.js host_storage_limit -> airsettings.js).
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

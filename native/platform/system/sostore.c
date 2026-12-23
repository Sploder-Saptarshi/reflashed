// SharedObject storage limits as in the browser Flash Player. AIR runs the same SharedObject code as Flash
// Player but its SettingsManager::GetDiskUsageLimit always says "no limit" (-2) and its
// SharedObject::UpdateClient has the step that asks the user for more room taken out. Flash Player gives each
// site 100 KB unless the user allows more; a flush() that needs more returns "pending", shows the Local
// Storage request, and the answer comes as a netStatus event (SharedObject.Flush.Success /
// SharedObject.Flush.Failed).
//  - GetDiskUsageLimit (weakened in privacyui, native/retarget/weak-symbols.txt): the page's Local Storage
//    setting for the movie's site, in bytes, -2 for no limit, -1 when the user denied it
//    (src/player/host/files/storage.ts host_storage_limit -> src/settings/record.ts).
//  - UpdateClient (renamed by native/retarget/ir-patches.txt, sharedobject): AIR's returns 0 when the data
//    does not fit; ir-patches.txt makes that case -1 ("pending", as Flash Player's) and reports the bytes
//    needed and free (reflashed_so_need). Then the request gets an id in the SharedObject (Flash Player's
//    field for it) and the page asks the user (host_storage_request); its answer (reflashed_storage_answer)
//    goes to Flash Player's own SharedObjectList::DiskUsageCallback, which writes the data and sends the
//    netStatus event, or sends Failed.
#include <stdint.h>
#include "../../air-names.h"

static int slen(const char *s) {
  int n = 0;
  while (s[n]) {
    n++;
  }
  return n;
}

int host_storage_limit(const char *url, int n);
int host_storage_request(int id, const char *url, int n, int need, int used);
void *SecurityContext_GetIdentifyingUrl(void *ctx);
static char last_url[2048];
static int last_limit = -2, need_bytes, free_bytes;

int SettingsManager_GetDiskUsageLimit(void *sm, int ctx) {
  (void)sm;
  const char *u = ctx ? *(const char **)SecurityContext_GetIdentifyingUrl((void *)(uintptr_t)ctx) : 0;
  if (!u) {
    return -2;
  }
  int n = slen(u);
  if (n >= (int)sizeof last_url) {
    n = sizeof last_url - 1;
  }
  for (int i = 0; i < n; i++) {
    last_url[i] = u[i];
  }
  last_url[n] = 0;
  return last_limit = host_storage_limit(last_url, n);
}

void reflashed_so_need(int need, int avail) {
  need_bytes = need;
  free_bytes = avail;
}

int air_orig_UpdateClient(void *so, _Bool f, double min, _Bool b);
void SharedObjectList_DiskUsageCallback(void *list, int id, int need);
#define SO_PLAYER 4  // SharedObject: CorePlayer*
#define SO_REQUEST 168  // SharedObject: the disk-usage request id DiskUsageCallback looks for
#define CP_SOLIST 2328  // CorePlayer: SharedObjectList*
static void *req_list;
static int req_need;

int SharedObject_UpdateClient(void *so, _Bool f, double min, _Bool b) {
  int r = air_orig_UpdateClient(so, f, min, b);
  // as in Flash Player: no question unless the caller may ask, none when the user denied storage
  if (r == -1 && (!f || last_limit < 0)) {
    return 0;
  }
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
void reflashed_storage_answer(int id, int ok) {
  if (req_list) {
    SharedObjectList_DiskUsageCallback(req_list, id, ok ? req_need : 0x7fffffff);
  }
}

// ---- the Settings panel (SettingsManager). AIR's ShowSettings is empty; the page shows the panel
// (src/settings/record.ts). Panels: -1 the last one, 0 privacy, 1 local storage, 2 microphone, 3 camera, 4
// the Settings Manager's web page, 5 display.
void host_show_settings(int panel);

// AVM1's System.showSettings
void SettingsManager_ShowSettings(void *sm, int panel) {
  (void)sm;
  host_show_settings(panel);
}

// AVM1's ASnative(2107, n), empty in AIR: 0 System.showSettings([panel]), 1/2 System.exactSettings, 3/4
// System.useCodepage. NativeInfo
struct ni {
  char *core;
  unsigned thread;
  int argc;
  char *argv;
  _Bool isNew;
  int ret, self, id;
};

#define CP_SPLAYER 428  // CorePlayer: ScriptPlayer*
#define CP_CODEPAGE 2760  // CorePlayer: the useCodepage flag
int CorePlayer_ToInt(void *cp, const void *a);
_Bool CorePlayer_ToBoolean(void *cp, const void *a);
void ScriptAtom_SetBoolean(void *a, _Bool v);
int CorePlayer_GetRepairedSecurityContext(void *cp);
_Bool SecurityContext_GetSettingsExact(int ctx);
void SecurityContext_SetSettingsExact(int ctx, _Bool v);

void SettingsManager_DispatchProc(struct ni *n) {
  int ctx = 0, panel = -1;
  if (n->id == 1 || n->id == 2) {
    if (!(ctx = CorePlayer_GetRepairedSecurityContext(n->core))) {
      return;
    }
  }
  switch (n->id) {
  case 0:
    if (n->argc > 0) {
      panel = CorePlayer_ToInt(n->core, n->argv);
      // Adobe's own pages only
      if (panel == -2 || (panel >= 6 && panel <= 8)) {
        ScriptAtom_SetBoolean(&n->ret, 0);
        return;
      }
      if (panel < 0 || panel > 12) {
        panel = -1;
      }
    }
    SettingsManager_ShowSettings(0, panel);
    break;
  case 1: ScriptAtom_SetBoolean(&n->ret, SecurityContext_GetSettingsExact(ctx)); break;
  case 2:
    if (n->argc > 0) {
      SecurityContext_SetSettingsExact(ctx, CorePlayer_ToBoolean(n->core, n->argv));
    }
    break;
  case 3: ScriptAtom_SetBoolean(&n->ret, n->core[CP_CODEPAGE]); break;
  case 4:
    if (n->argc > 0) {
      n->core[CP_CODEPAGE] = CorePlayer_ToBoolean(n->core, n->argv);
    }
    break;
  }
}

_Bool String_equalsLatin1(void *s, const char *t, int n);
void PlayerToplevel_checkNull(void *toplevel, void *p, const char *name);

void SecurityClass_showSettings(void *cls, void *panel) {
  static const struct {
    const char *name;
    int panel;
  } P[] = {{"default", -1}, {"privacy", 0}, {"localStorage", 1},   {"microphone", 2},
           {"camera", 3},   {"display", 5}, {"settingsManager", 4}};

  PlayerToplevel_checkNull(*(void **)(*(char **)((char *)cls + 8) + 4), panel, "panel");
  for (unsigned i = 0; i < sizeof P / sizeof *P; i++) {
    if (String_equalsLatin1(panel, P[i].name, -1)) {
      host_show_settings(P[i].panel);
      return;
    }
  }
}

// Stage.colorCorrection, empty in AIR (iOS): kept, like Flash Player does; a browser's canvas has the page's
// colours.
struct enumstr {
  const char *name;
  int value;
};
static const struct enumstr kColor[] = {{"default", 0}, {"on", 1}, {"off", 2}, {0, 0}};
static int colorCorrection;
void StageObject_RequireOwnerPermissions(void *);
void *PlayerScriptObject_toplevel(void *);
void *PlayerToplevel_enumToString(void *top, const struct enumstr *, const char *name, int v);
int PlayerToplevel_stringToEnum(void *top, const struct enumstr *, const char *name, void *s);

void *StageObject_get_colorCorrection(void *stage) {
  StageObject_RequireOwnerPermissions(stage);
  return PlayerToplevel_enumToString(PlayerScriptObject_toplevel(stage), kColor, "value", colorCorrection);
}

void StageObject_set_colorCorrection(void *stage, void *s) {
  StageObject_RequireOwnerPermissions(stage);
  colorCorrection = PlayerToplevel_stringToEnum(PlayerScriptObject_toplevel(stage), kColor, "value", s);
}

// AVM1's Stage properties. SWF 5 and 6 movies call them without a thread; Flash Player then uses the player's
// display list (CorePlayer::GetFirstDisplayList), AIR the current AS3 security context's, which such a movie
// has none of.
void air_orig_NativeStage(struct ni *n);

void NativeStage_DispatchProc(struct ni *n) {
  unsigned t = n->thread;
  if (!t) {
    n->thread = *(unsigned *)(n->core + CP_SPLAYER);
  }
  air_orig_NativeStage(n);
  n->thread = t;
}

// HandleSettingsDialog's part about local storage, for the movie's site (GetRootContext). check: the user
// changed the limit: when more is stored than it allows, everything the site stored goes. Returns the bytes
// in use.
#define ST_THREADOBJ 152  // ScriptThread: ThreadScriptObject*
#define SCO_CONTEXT 48  // ScriptObject: SecurityContext*
int SharedObject_GetCurrentDomainDiskUsage(void *cp, int ctx, const char *path, int medium);
void SharedObjectList_PurgeDomainData(void *list, int ctx, const char *path);

int reflashed_storage_usage(char *cp, int check) {
  char *sp = *(char **)(cp + CP_SPLAYER), *to = sp ? *(char **)(sp + ST_THREADOBJ) : 0;
  int ctx = to ? *(int *)(to + SCO_CONTEXT) : 0;
  if (!ctx) {
    return 0;
  }
  int used = SharedObject_GetCurrentDomainDiskUsage(cp, ctx, 0, 1);
  if (!check) {
    return used;
  }
  int limit = SettingsManager_GetDiskUsageLimit(0, ctx);
  if (limit == -2 || used <= limit) {
    return used;
  }
  SharedObjectList_PurgeDomainData(*(void **)(cp + CP_SOLIST), ctx, 0);
  return SharedObject_GetCurrentDomainDiskUsage(cp, ctx, 0, 1);
}

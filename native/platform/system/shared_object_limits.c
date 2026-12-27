// SharedObject storage limits as in the browser's Flash Player: each site has 100 KB unless the user allows
// more; a flush() that needs more returns "pending", the Local Storage request is shown, and the answer comes
// as a netStatus event (SharedObject.Flush.Success or SharedObject.Flush.Failed). AIR runs the same
// SharedObject code, but its SettingsManager::GetDiskUsageLimit always says "no limit" and its
// SharedObject::UpdateClient has the step that asks the user taken out.
//
// UpdateClient (renamed by native/retarget/ir-patches.txt, sharedobject) answers 0 when the data does not
// fit; ir-patches.txt makes that case -1 ("pending", as Flash Player's) and reports the bytes needed and
// free. Then the request gets an id in the SharedObject (Flash Player's field for it) and the page asks the
// user. The answer goes to Flash Player's own SharedObjectList::DiskUsageCallback, which writes the data and
// sends the netStatus event, or sends Failed.
#include "../../air_names.h"
#include "../fields.h"

// SharedObject
#define SHARED_OBJECT_PLAYER 4
#define SHARED_OBJECT_REQUEST 168  // the id DiskUsageCallback looks for

enum { PENDING = -1, NO_LIMIT = -2, DENIED = 0x7fffffff };

// The page's Local Storage setting for the movie's site (src/player/host/files/storage.ts): in bytes, or
// NO_LIMIT, or -1 when the user denied it
int host_storage_limit(const char *url, int length);
int host_storage_request(int id, const char *url, int length, int needed, int used);

void *memcpy(void *, const void *, size_t);
size_t strlen(const char *);
const char **SecurityContext_GetIdentifyingUrl(void *context);
int air_orig_UpdateClient(void *shared_object, _Bool may_ask, double least_space, _Bool b);
void SharedObjectList_DiskUsageCallback(void *list, int request, int limit);
int SharedObject_GetCurrentDomainDiskUsage(void *player, void *context, const char *path, int medium);
void SharedObjectList_PurgeDomainData(void *list, void *context, const char *path);

// What was last asked for
static struct {
  char url[2048];
  int url_length;
  int limit;
  int needed, free;  // bytes
} last = {.limit = NO_LIMIT};

static struct {
  void *list;  // SharedObjectList*
  int needed;
} request;

int SettingsManager_GetDiskUsageLimit(void *settings_manager, void *context) {
  (void)settings_manager;
  const char *url = context ? *SecurityContext_GetIdentifyingUrl(context) : NULL;
  if (!url) {
    return NO_LIMIT;
  }
  size_t length = strlen(url);
  last.url_length = (int)(length < sizeof last.url ? length : sizeof last.url - 1);
  memcpy(last.url, url, last.url_length);
  last.url[last.url_length] = 0;
  last.limit = host_storage_limit(last.url, last.url_length);
  return last.limit;
}

// From UpdateClient
void reflashed_so_need(int needed, int free) {
  last.needed = needed;
  last.free = free;
}

static void ask_for_room(void *shared_object) {
  static int requests;
  int id = ++requests;
  FIELD(shared_object, SHARED_OBJECT_REQUEST, int) = id;
  request.list = FIELD(FIELD(shared_object, SHARED_OBJECT_PLAYER, void *), PLAYER_SHARED_OBJECTS, void *);
  request.needed = last.needed;
  int used = last.limit - last.free;
  host_storage_request(id, last.url, last.url_length, last.needed, used < 0 ? 0 : used);
}

int SharedObject_UpdateClient(void *shared_object, _Bool may_ask, double least_space, _Bool b) {
  int result = air_orig_UpdateClient(shared_object, may_ask, least_space, b);
  if (result != PENDING) {
    return result;
  }
  // As in Flash Player: no question unless the caller may ask, none when the user denied storage
  if (!may_ask || last.limit < 0) {
    return 0;
  }
  ask_for_room(shared_object);
  return PENDING;
}

// The user's answer. When it is yes, the site's limit is already raised
void reflashed_storage_answer(int id, int is_allowed) {
  if (request.list) {
    SharedObjectList_DiskUsageCallback(request.list, id, is_allowed ? request.needed : DENIED);
  }
}

// HandleSettingsDialog's part about local storage, for the movie's site (GetRootContext): the bytes in use.
// When the user changed the limit and more is stored than it allows, everything the site stored goes
int reflashed_storage_usage(void *player, int is_limit_changed) {
  void *main_movie = FIELD(player, PLAYER_MAIN_MOVIE, void *);
  void *object = main_movie ? FIELD(main_movie, THREAD_OBJECT, void *) : NULL;
  void *context = object ? FIELD(object, OBJECT_CONTEXT, void *) : NULL;
  if (!context) {
    return 0;
  }
  int used = SharedObject_GetCurrentDomainDiskUsage(player, context, NULL, 1);
  if (!is_limit_changed) {
    return used;
  }
  int limit = SettingsManager_GetDiskUsageLimit(NULL, context);
  if (limit == NO_LIMIT || used <= limit) {
    return used;
  }
  SharedObjectList_PurgeDomainData(FIELD(player, PLAYER_SHARED_OBJECTS, void *), context, NULL);
  return SharedObject_GetCurrentDomainDiskUsage(player, context, NULL, 1);
}

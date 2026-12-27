// flash.net.LocalConnection: AIR for iOS ships the AS3 class as a stub, but the C++ LocalConnectionObject
// (LocalConnectionGlue) is compiled in. native/as3-api/patch_avmglue.py makes the stub's methods native in a
// copy of avmglue's ABC, and native_methods.c binds the functions of this file to them.
//
// Below them: how players on other pages and tabs come to share the messages.
#include "../script/native_methods.h"
#include "../../air_names.h"

void LocalConnectionObject_close(void *connection);
void LocalConnectionObject_connect(void *connection, void *name);
void *LocalConnectionObject_get_domain(void *connection);
void LocalConnectionObject_send(void *connection, void *name, void *method, int *arguments, int count);
int LocalConnectionObject_get_client(void *connection);
void LocalConnectionObject_set_client(void *connection, int atom);
_Bool LocalConnectionObject_get_isPerUser(void *connection);
void LocalConnectionObject_set_isPerUser(void *connection, _Bool value);
void LocalConnectionObject_allowDomain(void *connection, int *arguments, int count);
void LocalConnectionObject_allowInsecureDomain(void *connection, int *arguments, int count);

static uintptr_t close_connection(void *env, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_close(THIS);
  return UNDEFINED_ATOM;
}

static uintptr_t connect_to(void *env, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_connect(THIS, (void *)argv[1]);
  return UNDEFINED_ATOM;
}

static uintptr_t get_domain(void *env, int32_t argc, uint32_t *argv) {
  return (uintptr_t)LocalConnectionObject_get_domain(THIS);
}

static uintptr_t send_message(void *env, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_send(THIS, (void *)argv[1], (void *)argv[2], (int *)(argv + 3),
                             argc > 2 ? argc - 2 : 0);
  return UNDEFINED_ATOM;
}

static uintptr_t get_client(void *env, int32_t argc, uint32_t *argv) {
  return (uintptr_t)LocalConnectionObject_get_client(THIS);
}

static uintptr_t set_client(void *env, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_set_client(THIS, (int)argv[1]);
  return UNDEFINED_ATOM;
}

static uintptr_t get_is_per_user(void *env, int32_t argc, uint32_t *argv) {
  return LocalConnectionObject_get_isPerUser(THIS);
}

static uintptr_t set_is_per_user(void *env, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_set_isPerUser(THIS, argv[1] != 0);
  return UNDEFINED_ATOM;
}

static uintptr_t allow_domain(void *env, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_allowDomain(THIS, (int *)(argv + 1), argc);
  return UNDEFINED_ATOM;
}

static uintptr_t allow_insecure_domain(void *env, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_allowInsecureDomain(THIS, (int *)(argv + 1), argc);
  return UNDEFINED_ATOM;
}

// in the order of LOCAL_CONNECTION in patch_avmglue.py
const NativeFunction reflashed_local_connection_functions[LOCAL_CONNECTION_METHODS] = {
    close_connection, connect_to,      get_domain,      send_message, get_client,
    set_client,       get_is_per_user, set_is_per_user, allow_domain, allow_insecure_domain,
};

// Between players: the manager's block of messages is synced with the page's master copy
// (src/player/host/network/local-connection.ts host_lc_sync) around the outermost lock, and the lock time
// that dates messages comes from the wall clock, so players on other tabs (whose own clocks start at their
// page load) agree on how old a message is. LcdLock and LcdUnlock return the lock depth after the call.

// OsXLocalConnectionManager
#define MANAGER_BLOCK 36
#define MANAGER_LOCK_TIME 40

enum { BLOCK_SIZE = 64528 };

enum { FROM_PAGE, TO_PAGE };

void host_lc_sync(int direction, void *block, int size);
unsigned host_lc_ticks(void);
int air_orig_LcdLock(void *manager);
int air_orig_LcdUnlock(void *manager);

static void sync(void *manager, int direction) {
  void *block = *(void **)((char *)manager + MANAGER_BLOCK);
  if (block) {
    host_lc_sync(direction, block, BLOCK_SIZE);
  }
}

int OsXLocalConnectionManager_LcdLock(void *manager) {
  int depth = air_orig_LcdLock(manager);
  if (depth == 1) {
    sync(manager, FROM_PAGE);
    *(unsigned *)((char *)manager + MANAGER_LOCK_TIME) = host_lc_ticks();
  }
  return depth;
}

int OsXLocalConnectionManager_LcdUnlock(void *manager) {
  int depth = air_orig_LcdUnlock(manager);
  if (depth == 0) {
    sync(manager, TO_PAGE);
  }
  return depth;
}

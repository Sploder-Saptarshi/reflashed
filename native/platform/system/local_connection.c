// flash.net.LocalConnection: AIR for iOS ships the AS3 class as a stub, but the C++ LocalConnectionObject
// (LocalConnectionGlue) is compiled in. native/as3-api/patch_avmglue.py makes the stub's methods native in a
// copy of avmglue's ABC; these thunks bind them to LocalConnectionObject. PlayerAvmCore's fillInMethods call
// comes here (native/retarget/ir-patches.txt), so the table AIR fills is extended with ours.
#include <stdint.h>
#include <stddef.h>
#include "../../air-names.h"

typedef uintptr_t (*GprMethodProc)(void *env, int32_t argc, uint32_t *argv);

typedef struct {
  GprMethodProc thunker, samplerThunker;
  int32_t method_id;
} NativeMethodInfo;

// generated (patch_avmglue.py): close connect domain send client(get,set) isPerUser(get,set) allowDomain
// allowInsecureDomain
extern const int reflashed_lc_ids[10];
void NativeInitializer_fillInMethods(void *ni, const NativeMethodInfo *t);

void LocalConnectionObject_close(void *o);
void LocalConnectionObject_connect(void *o, void *name);
void *LocalConnectionObject_get_domain(void *o);
void LocalConnectionObject_send(void *o, void *conn, void *method, int *args, int argc);
int LocalConnectionObject_get_client(void *o);
void LocalConnectionObject_set_client(void *o, int atom);
_Bool LocalConnectionObject_get_isPerUser(void *o);
void LocalConnectionObject_set_isPerUser(void *o, _Bool v);
void LocalConnectionObject_allowDomain(void *o, int *args, int argc);
void LocalConnectionObject_allowInsecureDomain(void *o, int *args, int argc);

#define UNDEF 4  // undefinedAtom: what a void native returns
#define THIS ((void *)argv[0])

static uintptr_t t_close(void *e, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_close(THIS);
  return UNDEF;
}

static uintptr_t t_connect(void *e, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_connect(THIS, (void *)argv[1]);
  return UNDEF;
}

static uintptr_t t_domain(void *e, int32_t argc, uint32_t *argv) {
  return (uintptr_t)LocalConnectionObject_get_domain(THIS);
}

static uintptr_t t_send(void *e, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_send(THIS, (void *)argv[1], (void *)argv[2], (int *)(argv + 3),
                             argc > 2 ? argc - 2 : 0);
  return UNDEF;
}

static uintptr_t t_get_client(void *e, int32_t argc, uint32_t *argv) {
  return (uintptr_t)LocalConnectionObject_get_client(THIS);
}

static uintptr_t t_set_client(void *e, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_set_client(THIS, (int)argv[1]);
  return UNDEF;
}

static uintptr_t t_get_peruser(void *e, int32_t argc, uint32_t *argv) {
  return LocalConnectionObject_get_isPerUser(THIS);
}

static uintptr_t t_set_peruser(void *e, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_set_isPerUser(THIS, argv[1] != 0);
  return UNDEF;
}

static uintptr_t t_allow(void *e, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_allowDomain(THIS, (int *)(argv + 1), argc);
  return UNDEF;
}

static uintptr_t t_allow_insecure(void *e, int32_t argc, uint32_t *argv) {
  LocalConnectionObject_allowInsecureDomain(THIS, (int *)(argv + 1), argc);
  return UNDEF;
}

static const GprMethodProc thunks[10] = {t_close,      t_connect,       t_domain,      t_send,
                                         t_get_client, t_set_client,    t_get_peruser, t_set_peruser,
                                         t_allow,      t_allow_insecure};

extern const int reflashed_cm_ids[38];  // ContextMenu family (context_menu_classes.c)
extern const GprMethodProc reflashed_cm_thunks[38];

void reflashed_fillInMethods(void *ni, const NativeMethodInfo *table) {
  static NativeMethodInfo lc[10 + 38 + 1];
  NativeInitializer_fillInMethods(ni, table);
  for (int i = 0; i < 10; i++) {
    lc[i].thunker = lc[i].samplerThunker = thunks[i];
    lc[i].method_id = reflashed_lc_ids[i];
  }
  for (int i = 0; i < 38; i++) {
    lc[10 + i].thunker = lc[10 + i].samplerThunker = reflashed_cm_thunks[i];
    lc[10 + i].method_id = reflashed_cm_ids[i];
  }
  lc[10 + 38].method_id = -1;
  NativeInitializer_fillInMethods(ni, lc);
}

// Between players: the manager's 64528-byte block is synced with the page's master copy
// (src/player/host/network/local-connection.ts host_lc_sync) around the outermost lock, and the lock time
// that dates messages comes from the wall clock, so players on other tabs (whose own clocks start at their
// page load) agree on how old a message is. OsXLocalConnectionManager (armv7 layout): +36 the block, +40 the
// lock time. LcdLock/LcdUnlock return the lock depth after the call.
#define LC_BLOCK 64528
extern void host_lc_sync(int dir, void *mem, int n);
extern unsigned host_lc_ticks(void);
int air_orig_LcdLock(void *m);
int air_orig_LcdUnlock(void *m);

int OsXLocalConnectionManager_LcdLock(void *m) {
  int r = air_orig_LcdLock(m);
  if (r == 1) {
    void *mem = *(void **)((char *)m + 36);
    if (mem) {
      host_lc_sync(0, mem, LC_BLOCK);
    }
    *(unsigned *)((char *)m + 40) = host_lc_ticks();
  }
  return r;
}

int OsXLocalConnectionManager_LcdUnlock(void *m) {
  int r = air_orig_LcdUnlock(m);
  if (r == 0) {
    void *mem = *(void **)((char *)m + 36);
    if (mem) {
      host_lc_sync(1, mem, LC_BLOCK);
    }
  }
  return r;
}

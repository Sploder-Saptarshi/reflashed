// flash.net.LocalConnection: AIR for iOS ships the AS3 class as a stub, but the C++ LocalConnectionObject
// (LocalConnectionGlue) is compiled in. tools/air/lcabc.py makes the stub's methods native in a copy of
// avmglue's ABC; these thunks bind them to LocalConnectionObject. PlayerAvmCore's fillInMethods call comes
// here (tools/air/irpatch.txt), so the table AIR fills is extended with ours.
#include <stdint.h>
#include <stddef.h>

typedef uintptr_t (*GprMethodProc)(void *env, int32_t argc, uint32_t *argv);

typedef struct {
  GprMethodProc thunker, samplerThunker;
  int32_t method_id;
} NativeMethodInfo;

// generated (lcabc.py): close connect domain send client(get,set) isPerUser(get,set) allowDomain
// allowInsecureDomain
extern const int air_lc_ids[10];
void _ZN7avmplus17NativeInitializer13fillInMethodsEPKNS_16NativeMethodInfoE(void *ni,
                                                                            const NativeMethodInfo *t);

void _ZN7avmplus21LocalConnectionObject5closeEv(void *o);
void _ZN7avmplus21LocalConnectionObject7connectEPNS_6StringE(void *o, void *name);
void *_ZN7avmplus21LocalConnectionObject10get_domainEv(void *o);
void _ZN7avmplus21LocalConnectionObject4sendEPNS_6StringES2_Pii(void *o, void *conn, void *method, int *args,
                                                                int argc);
int _ZNK7avmplus21LocalConnectionObject10get_clientEv(void *o);
void _ZN7avmplus21LocalConnectionObject10set_clientEi(void *o, int atom);
_Bool _ZNK7avmplus21LocalConnectionObject13get_isPerUserEv(void *o);
void _ZN7avmplus21LocalConnectionObject13set_isPerUserEb(void *o, _Bool v);
void _ZN7avmplus21LocalConnectionObject11allowDomainEPii(void *o, int *args, int argc);
void _ZN7avmplus21LocalConnectionObject19allowInsecureDomainEPii(void *o, int *args, int argc);

#define UNDEF 4  // undefinedAtom: what a void native returns
#define THIS ((void *)argv[0])

static uintptr_t t_close(void *e, int32_t argc, uint32_t *argv) {
  _ZN7avmplus21LocalConnectionObject5closeEv(THIS);
  return UNDEF;
}

static uintptr_t t_connect(void *e, int32_t argc, uint32_t *argv) {
  _ZN7avmplus21LocalConnectionObject7connectEPNS_6StringE(THIS, (void *)argv[1]);
  return UNDEF;
}

static uintptr_t t_domain(void *e, int32_t argc, uint32_t *argv) {
  return (uintptr_t)_ZN7avmplus21LocalConnectionObject10get_domainEv(THIS);
}

static uintptr_t t_send(void *e, int32_t argc, uint32_t *argv) {
  _ZN7avmplus21LocalConnectionObject4sendEPNS_6StringES2_Pii(THIS, (void *)argv[1], (void *)argv[2],
                                                             (int *)(argv + 3), argc > 2 ? argc - 2 : 0);
  return UNDEF;
}

static uintptr_t t_get_client(void *e, int32_t argc, uint32_t *argv) {
  return (uintptr_t)_ZNK7avmplus21LocalConnectionObject10get_clientEv(THIS);
}

static uintptr_t t_set_client(void *e, int32_t argc, uint32_t *argv) {
  _ZN7avmplus21LocalConnectionObject10set_clientEi(THIS, (int)argv[1]);
  return UNDEF;
}

static uintptr_t t_get_peruser(void *e, int32_t argc, uint32_t *argv) {
  return _ZNK7avmplus21LocalConnectionObject13get_isPerUserEv(THIS);
}

static uintptr_t t_set_peruser(void *e, int32_t argc, uint32_t *argv) {
  _ZN7avmplus21LocalConnectionObject13set_isPerUserEb(THIS, argv[1] != 0);
  return UNDEF;
}

static uintptr_t t_allow(void *e, int32_t argc, uint32_t *argv) {
  _ZN7avmplus21LocalConnectionObject11allowDomainEPii(THIS, (int *)(argv + 1), argc);
  return UNDEF;
}

static uintptr_t t_allow_insecure(void *e, int32_t argc, uint32_t *argv) {
  _ZN7avmplus21LocalConnectionObject19allowInsecureDomainEPii(THIS, (int *)(argv + 1), argc);
  return UNDEF;
}

static const GprMethodProc thunks[10] = {t_close,      t_connect,       t_domain,      t_send,
                                         t_get_client, t_set_client,    t_get_peruser, t_set_peruser,
                                         t_allow,      t_allow_insecure};

extern const int air_cm_ids[38];  // ContextMenu family (ctxmenu.c)
extern const GprMethodProc air_cm_thunks[38];

void air_fillInMethods(void *ni, const NativeMethodInfo *table) {
  static NativeMethodInfo lc[10 + 38 + 1];
  _ZN7avmplus17NativeInitializer13fillInMethodsEPKNS_16NativeMethodInfoE(ni, table);
  for (int i = 0; i < 10; i++) {
    lc[i].thunker = lc[i].samplerThunker = thunks[i];
    lc[i].method_id = air_lc_ids[i];
  }
  for (int i = 0; i < 38; i++) {
    lc[10 + i].thunker = lc[10 + i].samplerThunker = air_cm_thunks[i];
    lc[10 + i].method_id = air_cm_ids[i];
  }
  lc[10 + 38].method_id = -1;
  _ZN7avmplus17NativeInitializer13fillInMethodsEPKNS_16NativeMethodInfoE(ni, lc);
}

// Between players: the manager's 64528-byte block is synced with the page's master copy
// (src/player/host/local-connection.ts host_lc_sync) around the outermost lock, and the lock time that dates
// messages comes from the wall clock, so players on other tabs (whose own clocks start at their page load)
// agree on how old a message is. OsXLocalConnectionManager (armv7 layout): +36 the block, +40 the lock time.
// LcdLock/LcdUnlock return the lock depth after the call.
#define LC_BLOCK 64528
extern void host_lc_sync(int dir, void *mem, int n);
extern unsigned host_lc_ticks(void);
int air_orig_LcdLock(void *m);
int air_orig_LcdUnlock(void *m);

int _ZN25OsXLocalConnectionManager7LcdLockEv(void *m) {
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

int _ZN25OsXLocalConnectionManager9LcdUnlockEv(void *m) {
  int r = air_orig_LcdUnlock(m);
  if (r == 0) {
    void *mem = *(void **)((char *)m + 36);
    if (mem) {
      host_lc_sync(1, mem, LC_BLOCK);
    }
  }
  return r;
}

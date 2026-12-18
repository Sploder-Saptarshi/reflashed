/* PPAPI "browser" side: PPB_GetInterface and PPB_* function tables for libpepflashplayer.so.
   Every requested interface gets a table of PPB_NSLOT fake function addresses (0xf4000000 + iface*0x400 + slot*4... see below);
   calls into them reach rt_ppb_call(), which logs and dispatches by (interface name, slot). Unimplemented slots return 0. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "rt.h"
#define ARG(n) LD32(esp + 4 + 4 * (n))
__attribute__((import_module("env"), import_name("host_log"))) void host_log(const char *s);
#define PPB_BASE 0xf4000000u
#define PPB_NSLOT 128
#define PPB_MAXIF 128
static char *ifname[PPB_MAXIF]; static int nif;
/* fake address of slot s of interface i: PPB_BASE + (i*PPB_NSLOT + s)*16 */
static u32 ppb_get(const char *name) {
  int i; for (i = 0; i < nif; i++) if (!strcmp(ifname[i], name)) break;
  if (i == nif) { if (nif >= PPB_MAXIF) return 0; ifname[nif++] = strdup(name); }
  u32 tab = (u32)(unsigned long)calloc(PPB_NSLOT, 4);
  for (int s = 0; s < PPB_NSLOT; s++) ST32(tab + 4 * s, PPB_BASE + (i * PPB_NSLOT + s) * 16);
  return tab;
}
/* known name -> returns table; unknown names return NULL (player falls back or disables features) */
static int ppb_known(const char *n) {
  static const char *no[] = { "PPB_Flash_Print", "PPB_Flash_DRM", "PPB_MouseLock", "PPB_Gamepad", "PPB_VideoDecoder", 0 };
  for (int i = 0; no[i]; i++) if (!strncmp(n, no[i], strlen(no[i]))) return 0;
  return 1;
}
u32 rt_ppb_get_fn(void) { return PPB_BASE + PPB_MAXIF * PPB_NSLOT * 16; }   /* address handed to PPP_InitializeModule as get_browser_interface */
int rt_ppb_call(u32 t) {
  char b[160];
  if (t == rt_ppb_get_fn()) {   /* const void *PPB_GetInterface(const char *name) */
    const char *n = (const char *)(unsigned long)ARG(0);
    u32 r = ppb_known(n) ? ppb_get(n) : 0;
    snprintf(b, sizeof b, "PPB_GetInterface %s -> %x", n, r); host_log(b);
    eax = r; esp += 4; return 1;
  }
  u32 k = (t - PPB_BASE) / 16; if (k >= PPB_MAXIF * PPB_NSLOT) return 0;
  snprintf(b, sizeof b, "PPB call %s[%u] a0=%x a1=%x a2=%x", ifname[k / PPB_NSLOT], k % PPB_NSLOT, ARG(0), ARG(1), ARG(2)); host_log(b);
  eax = 0; esp += 4; return 1;
}
/* call PPP_InitializeModule(module_id, get_browser_interface) at fn; returns eax */
u32 rt_ppp_init(u32 fn) {
  esp -= 4; ST32(esp, rt_ppb_get_fn()); esp -= 4; ST32(esp, 0x1234); esp -= 4; ST32(esp, 0);
  call_ind(fn); esp += 8; return eax;
}
u32 rt_ppp_getif(u32 fn, const char *name) {
  esp -= 4; ST32(esp, (u32)(unsigned long)name); esp -= 4; ST32(esp, 0); call_ind(fn); esp += 4; return eax;
}

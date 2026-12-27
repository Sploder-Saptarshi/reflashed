// What a movie's ActionScript 3 runs in, as in Flash Player rather than an AIR app: its application domain,
// API version and bug compatibility. native/retarget/ir-patches.txt calls these.
#include <stddef.h>
#include "../../air_names.h"

void GC_WriteBarrier(const void *address, const void *value);
int air_orig_getDefaultAPI(void *core);

// The main movie's application domain. AIR sets the main SWF's DomainEnv (ScriptPlayer+1500) to the player's
// own, so its classes join flash.*'s domain and every ApplicationDomain made later (new ApplicationDomain(),
// a Loader's LoaderContext) inherits them: a loaded SWF that defines a class of the same name gets the main
// movie's instead (creator5_b21: VerifyError #1053, illegal override). Flash Player gives the main movie a
// domain of its own, a child of the system domain. PlayerAvmCore::GetToplevel has already made one (the
// security domain's, which ApplicationDomain.currentDomain returns) when Runtime::initCommon would replace it
// on the runtime's root player: that one is kept, and runtime::playContent's player, the one the movie runs
// in, gets it too (both writes go through here).
void reflashed_root_domainenv(void **slot, void *players_own) {
  static void *movies_own;
  if (!*slot) {
    GC_WriteBarrier(slot, movies_own ? movies_own : players_own);
  } else if (!movies_own) {
    movies_own = *slot;
  }
}

// ActionScript API versions. AIR's CorePlayer keeps the movie's version in the AIR series (AIR_3_3 for a SWF
// 16 movie). Its Flash Player twin is the version whose AIR equivalent it is (SWF_16 for AIR_3_3), or else
// the newest one before it. The VM's own version (VM_INTERNAL, the last), which is in both series, stays as
// it is.
enum { AIR_SERIES = 1, FLASH_PLAYER_SERIES = 2 };

extern const int kApiVersionSeriesTransfer[][2];  // [0]: its AIR equivalent
extern const unsigned kApiVersionSeriesMembership[];

static _Bool is_flash_players(int version) {
  return (kApiVersionSeriesMembership[version] & FLASH_PLAYER_SERIES) != 0;
}

int PlayerAvmCore_getDefaultAPI(void *core) {
  int version = air_orig_getDefaultAPI(core);
  if (!(kApiVersionSeriesMembership[version] & AIR_SERIES) || is_flash_players(version)) {
    return version;
  }
  for (int twin = version; twin > 0; twin--) {
    if (is_flash_players(twin) && kApiVersionSeriesTransfer[twin][0] == version) {
      return twin;
    }
  }
  while (version > 0 && !is_flash_players(version)) {
    version--;
  }
  return version;
}

// AIR's Runtime::initCommon gives the main movie's ScriptPlayer the latest BugCompatibility (34) for
// application content; Flash Player derives it from the SWF's version (ScriptPlayer::SwfBugCompatibility ->
// CalcBugCompatibilityVersion, lazily). initCommon's two calls come here, so the lazy path runs. E.g.
// gotoAndStop("") on a label-less clip throws #2109 only for SWF 11 and up.
void reflashed_init_bugcompat(void *player, int version) {
  (void)player;
  (void)version;
}

// getURL and navigateToURL. AIR limits links to a list of schemes per sandbox (none at all for the web: every
// navigateToURL threw #2193).
#include "page.h"

// $W/facts/layouts
typedef struct {
  char unused[32];
  char *url, *window, *post;
  int post_length;
  char *headers;
} URLRequest;

int host_navigate(const char *url, const char *window, const char *post, int post_length,
                  const char *headers);
int CorePlayer_CalcCorePlayerVersion(const void *player);
char *CreateURLAsEscapedMBCS(const char *url, int version);
_Bool reflashed_fscommand(void *player, const char *url, const char *arguments);  // full_screen.c

// Flash Player's version of this check allows everything (the other checks still run)
_Bool CorePlayer_StrictValidateURLForNavigate(void *player, const char *url, int context, _Bool flag) {
  return 1;
}

// CorePlayer::GetURL drops fscommands (ir-patches.txt asks here instead): not NULL when it was one
const char *reflashed_fscommand_url(const char *url, void *player, URLRequest *request) {
  return url && reflashed_fscommand(player, url, request->window) ? url : NULL;
}

// PlatformPlayerBase::DoNavigateToURLImpl. AIR for iOS escaped the whole address for SWFs before version 15,
// "%" included (%2D arrived as %252D), and dropped the target window, POST data and headers. Flash Player
// escapes only what is not ASCII.
_Bool CTPlayer_DoNavigateToURLImpl(void *player, URLRequest *request) {
  if (!request || !request->url) {
    return 0;
  }
  char *url = CreateURLAsEscapedMBCS(request->url, CorePlayer_CalcCorePlayerVersion(player));
  if (!url) {
    return 0;
  }
  int post_length = request->post ? request->post_length : -1;
  _Bool opened = host_navigate(url, request->window, request->post, post_length, request->headers);
  SystemDelete(url);
  return opened;
}

// The page's address, and addresses relative to it. The plug-in handed relative addresses to the browser as
// they were, which took them against the page (FP35's CorePlayer::ResolveBrowserURL: "." or a directory in
// the base parameter come first); sounds and videos go through ResolveURL, against the SWF or the base. AIR
// takes all of them against the SWF.
#include "page.h"

typedef struct {
  void *context;
} SecurityContextRef;  // MMgc::GCRef, passed as its pointer

enum { URL_RESOLUTION_SIZE = 64, MAX_ADDRESS = 8192, MAX_BASE = 4096 };

// CorePlayer::PageURL_t
enum { HAS_ADDRESS, NO_ADDRESS };

void *SystemNew(unsigned long size, int options);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
// on zeroed memory: its constructor
void UrlResolution_Set(void *resolution, const char *url, const void *base, _Bool flag);
void *UrlResolution_destroyBase(void *resolution);
void air_orig_ResolveBrowserURL(void *result, void *player, const char *url, SecurityContextRef context);
void air_orig_ResolveURL2(void *result, void *player, const char *url, SecurityContextRef context,
                          _Bool flag);

// The caller frees the address
static void give_address(PageParameter which, int *status, char **result) {
  static char address[MAX_ADDRESS];
  int length = host_page_param(which, address, sizeof address);
  *status = NO_ADDRESS;
  *result = NULL;
  if (length > 0) {
    *status = HAS_ADDRESS;
    *result = memcpy(SystemNew(length + 1, 0), address, length + 1);
  }
}

void CorePlayer_GetAbsolutePageURL(void *player, int *status, char **result) {
  (void)player;
  give_address(PAGE_ADDRESS, status, result);
}

void CorePlayer_GetTopWindowPageURL(void *player, int *status, char **result) {
  (void)player;
  give_address(TOP_WINDOW_ADDRESS, status, result);
}

static _Bool resolve_on_page(void *result, const char *url) {
  static char page[MAX_BASE];
  static int length = -1;
  if (length < 0) {
    length = host_page_param(RESOLVE_AGAINST, page, sizeof page);
  }
  if (length <= 0 || !url) {
    return 0;
  }
  _Alignas(8) char base[URL_RESOLUTION_SIZE] = {0};
  UrlResolution_Set(base, page, NULL, 0);
  memset(result, 0, URL_RESOLUTION_SIZE);
  UrlResolution_Set(result, url, base, 1);
  UrlResolution_destroyBase(base);
  return 1;
}

void CorePlayer_ResolveBrowserURL(void *result, void *player, const char *url, SecurityContextRef context) {
  if (!resolve_on_page(result, url)) {
    air_orig_ResolveBrowserURL(result, player, url, context);
  }
}

// AIR makes a request's address absolute with this one before the other sees it
void CorePlayer_ResolveURL2(void *result, void *player, const char *url, SecurityContextRef context,
                            _Bool flag) {
  if (!resolve_on_page(result, url)) {
    air_orig_ResolveURL2(result, player, url, context, flag);
  }
}

// Movies as the browser's Flash Player sees them.
//
// A movie is packaged as the AIR app's own SWF, app:/<name>, which puts it in AIR's "application" sandbox,
// with AIR's storage folder and app:/ as its address. Flash Player puts a web page's SWF in the "remote"
// sandbox of its site, files its SharedObjects by site and SWF path, and reports its URL (sitelocks test
// loaderInfo.url).
//
// Every security context gets its URL in SecurityContextTable::GetContextForURLCore. An app:/ URL is changed
// there to the web address it stands for (src/player/host/files/app-bundle.ts host_map_url: the page's SWF
// URL for the main movie, other files relative to it), so the realm ("remote"), the domain, relative URLs,
// policy files and the SharedObject folder (#SharedObjects/<random>/<host>/<swf path>/<name>.sol) follow
// Flash Player's rules from the real address. LoaderInfo's url and loaderURL are changed the same way.
//
// native/retarget/ir-patches.txt (SecurityContext, LoaderInfoGlue) renames AIR's functions.
#include <stddef.h>
#include "../../air_names.h"
#include "../fields.h"
#include "../utf8_string.h"

#define VTABLE_TRAITS 20
#define TRAITS_CORE 4  // AvmCore*

int strncmp(const char *, const char *, size_t);
size_t strlen(const char *);
void *realloc(void *, size_t);

int host_map_url(const char *url, int length, char *address, int size);
void *AvmCore_newStringUTF8(void *core, const char *text, int length, _Bool strict);
void *air_orig_get_url(void *loader_info);
void *air_orig_get_loaderURL(void *loader_info);
void UrlResolution_Set(void *resolution, const char *url, const void *base, _Bool flag);
unsigned char *CoreGlobals_GetLocalEnforcement(void *globals);
int air_orig_GetContextForURLCore(void *table, void *resolution, int a, _Bool b, _Bool c, int d, int e,
                                  _Bool f, int g, _Bool h);

static _Bool begins_with(const char *text, const char *start) {
  return !strncmp(text, start, strlen(start));
}

// The web address of an app:/ URL, until the next call; NULL for other URLs. It has room for any length: with
// NULL the movie would keep its app:/ URL, and AIR's "application" sandbox with it
static const char *web_address(const char *url, int length) {
  static char *address;
  static int size;
  if (!url || !begins_with(url, "app:/")) {
    return NULL;
  }
  int mapped = host_map_url(url, length, address, size);
  if (mapped >= size) {  // no room: it says how much it takes
    size = mapped + 1;
    address = realloc(address, size);
    mapped = host_map_url(url, length, address, size);
  }
  return mapped > 0 ? address : NULL;
}

static void *core_of(void *object) {
  void *vtable = FIELD(object, OBJECT_VTABLE, void *);
  return FIELD(FIELD(vtable, VTABLE_TRAITS, void *), TRAITS_CORE, void *);
}

static void *with_web_address(void *loader_info, void *url) {
  if (!url) {
    return NULL;
  }
  StUTF8String utf8;
  StUTF8String_construct(&utf8, url);
  const char *address = web_address(utf8.text, utf8.length);
  StUTF8String_destroy(&utf8);
  return address ? AvmCore_newStringUTF8(core_of(loader_info), address, (int)strlen(address), 0) : url;
}

void *LoaderInfoObject_get_url(void *loader_info) {
  return with_web_address(loader_info, air_orig_get_url(loader_info));
}

void *LoaderInfoObject_get_loaderURL(void *loader_info) {
  return with_web_address(loader_info, air_orig_get_loaderURL(loader_info));
}

int SecurityContextTable_GetContextForURLCore(void *table, void *resolution, int a, _Bool b, _Bool c, int d,
                                              int e, _Bool f, int g, _Bool h) {
  const char *url = resolution ? FIELD(resolution, 0, const char *) : NULL;
  const char *address = url ? web_address(url, (int)strlen(url)) : NULL;
  if (address && !begins_with(address, "app:")) {
    UrlResolution_Set(resolution, address, NULL, 0);
    // A file the visitor opened (its address is file:///<name>) is trusted, as every movie the standalone
    // player opens: without that a movie with the "use network" bit has no local files and the others no
    // network, and many refuse to start.
    if (begins_with(address, "file:")) {
      void *globals = FIELD(table, 0, void *);
      CoreGlobals_GetLocalEnforcement(globals)[0] = 0;
    }
  }
  return air_orig_GetContextForURLCore(table, resolution, a, b, c, d, e, f, g, h);
}

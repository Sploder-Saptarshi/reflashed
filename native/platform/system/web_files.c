// A file the app's bundle does not have is fetched from the web, relative to the SWF's own URL (a synchronous
// request), the way Flash Player in a page resolves a relative URL like "data.txt" against the movie. Each
// miss is asked for once.
#include "file_system.h"

int host_bundle_fetch(const char *name, unsigned char **data);  // its size, or -1; *data is malloc'ed

// Names the runtime itself probes for (config files, the launch screen)
static const char *const runtimes_own[] = {
    "mms.cfg",    "oem.cfg",  "telemetry.cfg", ".telemetry.cfg", "LaunchScreen.storyboardc",
    "Info.plist", "META-INF", "mimetype",      "Default",        "AppIcon"};

enum { RUNTIMES_OWN = sizeof runtimes_own / sizeof *runtimes_own, MAX_MISSING = 256 };

static char *missing[MAX_MISSING];
static int missing_count;

static _Bool is_runtimes_own(const char *name) {
  for (int i = 0; i < RUNTIMES_OWN; i++) {
    size_t length = strlen(runtimes_own[i]);
    if (!strncmp(name, runtimes_own[i], length) &&
        (!name[length] || name[length] == '/' || name[length] == '.')) {
      return 1;
    }
  }
  return 0;
}

static _Bool is_known_missing(const char *name) {
  for (int i = 0; i < missing_count; i++) {
    if (!strcmp(missing[i], name)) {
      return 1;
    }
  }
  return 0;
}

File *reflashed_file_fetch(const char *path) {
  static const char folder[] = BUNDLE "/";
  if (strncmp(path, folder, sizeof folder - 1)) {
    return NULL;
  }
  const char *name = path + sizeof folder - 1;
  if (!*name || is_runtimes_own(name) || is_known_missing(name)) {
    return NULL;
  }
  unsigned char *data = NULL;
  int size = host_bundle_fetch(name, &data);
  if (size < 0) {
    if (missing_count < MAX_MISSING) {
      missing[missing_count++] = strdup(name);
    }
    return NULL;
  }
  File *file = reflashed_file_make(path, 0);
  reflashed_file_set_data(file, data, size);
  return file;
}

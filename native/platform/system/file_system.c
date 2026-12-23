// In-memory file system for the player: the app bundle (filled by the host before main) and the app's
// writable home (Documents, Library, tmp). file_descriptors.c and stdio.c are over it.
#include "file_system.h"

#define BUNDLE "/var/mobile/Containers/Bundle/Application/AIR/AIRApp.app"
#define HOME "/var/mobile/Containers/Data/Application/AIR"

const char *fw_bundle_path(void) {
  return BUNDLE;
}

const char *fw_documents_path(void) {
  return HOME "/Documents";
}

static node *tab[1024];

static unsigned h(const char *s) {
  unsigned x = 2166136261u;
  while (*s) {
    x ^= (unsigned char)*s++;
    x *= 16777619u;
  }
  return x & 1023;
}

static char *norm(const char *p) {  // collapse //, ., .. and a trailing slash
  size_t n = strlen(p);
  char *o = malloc(n + 2);
  size_t k = 0;
  for (size_t i = 0; i < n;) {
    while (i < n && p[i] == '/') {
      i++;
    }
    if (i >= n) {
      break;
    }
    size_t j = i;
    while (j < n && p[j] != '/') {
      j++;
    }
    if (j - i == 1 && p[i] == '.') {
      i = j;
      continue;
    }
    if (j - i == 2 && p[i] == '.' && p[i + 1] == '.') {
      while (k > 0 && o[k - 1] != '/') {
        k--;
      }
      if (k > 0) {
        k--;
      }
      i = j;
      continue;
    }
    o[k++] = '/';
    memcpy(o + k, p + i, j - i);
    k += j - i;
    i = j;
  }
  if (!k) {
    o[k++] = '/';
  }
  o[k] = 0;
  return o;
}

int fw_vfs_trace;  // set by the host: log each lookup of a path that does not exist
void host_log(const char *s, int n);
// A file the app's bundle does not have is fetched from the web, relative to the SWF's own URL
// (host_bundle_fetch: a synchronous request), the way Flash Player in a page resolves a relative URL like
// "data.txt" against the movie. Names the runtime itself probes for (config files, the launch screen) are not
// fetched, and each miss is fetched once.
int host_bundle_fetch(const char *rel, unsigned char **data);  // length, or -1; *data malloc'ed
static const char *const noFetch[] = {"mms.cfg",
                                      "oem.cfg",
                                      "telemetry.cfg",
                                      ".telemetry.cfg",
                                      "LaunchScreen.storyboardc",
                                      "Info.plist",
                                      "META-INF",
                                      "mimetype",
                                      "Default",
                                      "AppIcon",
                                      0};
static char *missed[256];
static int nmissed;

static node *fetch(const char *p) {
  size_t bl = strlen(BUNDLE);
  // NOLINTNEXTLINE(clang-analyzer-core.uninitialized.Branch): p is at least as long as what it begins with
  if (strncmp(p, BUNDLE "/", bl + 1) || !p[bl + 1]) {
    return 0;
  }
  const char *rel = p + bl + 1;
  for (int i = 0; noFetch[i]; i++) {
    size_t k = strlen(noFetch[i]);
    if (!strncmp(rel, noFetch[i], k) && (!rel[k] || rel[k] == '/' || rel[k] == '.')) {
      return 0;
    }
  }
  for (int i = 0; i < nmissed; i++) {
    if (!strcmp(missed[i], rel)) {
      return 0;
    }
  }
  unsigned char *d = 0;
  int n = host_bundle_fetch(rel, &d);
  if (n < 0) {
    if (nmissed < 256) {
      size_t k = strlen(rel);
      missed[nmissed] = malloc(k + 1);
      memcpy(missed[nmissed++], rel, k + 1);
    }
    return 0;
  }
  node *x = fs_make(p, 0);
  x->data = d;
  x->size = x->cap = n;
  return x;
}

node *fs_find(const char *path) {
  char *p = norm(path);
  node *r = 0;
  for (node *x = tab[h(p)]; x; x = x->next) {
    if (!strcmp(x->path, p)) {
      r = x;
      break;
    }
  }
  if (!r) {
    r = fetch(p);
  }
  if (!r && fw_vfs_trace) {
    char b[600];
    int n = 0;
    const char *m = "[vfs] no such path: ";
    while (m[n]) {
      b[n] = m[n];
      n++;
    }
    for (const char *q = path; *q && n < 590; q++) {
      b[n++] = *q;
    }
    host_log(b, n);
  }
  free(p);
  return r;
}

node *fs_make(const char *path, int dir) {
  char *p = norm(path);
  for (node *x = tab[h(p)]; x; x = x->next) {
    if (!strcmp(x->path, p)) {
      free(p);
      return x;
    }
  }
  node *x = calloc(1, sizeof *x);
  x->path = p;
  x->dir = dir;
  x->next = tab[h(p)];
  tab[h(p)] = x;
  x->mtime = x->ctime = host_date();
  // parents
  size_t n = strlen(p);
  while (n > 1 && p[n - 1] != '/') {
    n--;
  }
  if (n > 1) {
    char *par = malloc(n);
    memcpy(par, p, n - 1);
    par[n - 1] = 0;
    fs_make(par, 1);
    free(par);
  }
  return x;
}

static void drop(node *x) {
  unsigned k = h(x->path);
  for (node **pp = &tab[k]; *pp; pp = &(*pp)->next) {
    if (*pp == x) {
      *pp = x->next;
      break;
    }
  }
  free(x->path);
  free(x->data);
  free(x);
}

void fs_own(node *x) {  // bring a held file's bytes in, before it is changed
  if (!x->held) {
    return;
  }
  x->data = malloc(x->size + 1);
  host_file_read(x->held, 0, x->data, (int)x->size);
  x->cap = x->size;
  x->held = 0;
}

void fw_vfs_add_held(const char *path, int held, long size) {
  node *x = fs_make(path, 0);
  free(x->data);
  x->data = 0;
  x->held = held;
  x->size = x->cap = size;
}

// host: add a bundle (or restored) file; takes ownership of data (malloc'ed)
void fw_vfs_add_file(const char *path, unsigned char *data, long size) {
  node *x = fs_make(path, 0);
  free(x->data);
  x->held = 0;
  x->data = data;
  x->size = x->cap = size;
}

static int inited;

void fs_init(void) {
  if (inited) {
    return;
  }
  inited = 1;
  fs_make(HOME "/Documents", 1);
  fs_make(HOME "/Library/Caches", 1);
  fs_make(HOME "/Library/Application Support", 1);
  fs_make(HOME "/tmp", 1);
  fs_make(BUNDLE, 1);
}

int fw_vfs_stat(const char *path, int *isdir, long *size) {
  fs_init();
  node *x = fs_find(path);
  if (!x) {
    return -1;
  }
  *isdir = x->dir;
  *size = x->size;
  return 0;
}

int fw_vfs_times(const char *path, double *mtime, double *ctime) {
  fs_init();
  node *x = fs_find(path);
  if (!x) {
    return -1;
  }
  *mtime = x->mtime;
  *ctime = x->ctime;
  return 0;
}

// host: a file the user picked
void fw_vfs_set_times(const char *path, double t) {
  node *x = fs_find(path);
  if (x) {
    x->mtime = x->ctime = t;
  }
}

int fw_vfs_mkdir(const char *path) {
  fs_init();
  node *x = fs_find(path);
  if (x) {
    return x->dir ? 0 : -1;
  }
  fs_make(path, 1);
  return 0;
}

int fw_vfs_unlink(const char *path) {
  fs_init();
  node *x = fs_find(path);
  if (!x) {
    return -1;
  }
  host_vfs_changed(x->path, 2);
  drop(x);
  return 0;
}

int fw_vfs_rename(const char *a, const char *b) {
  fs_init();
  node *x = fs_find(a);
  if (!x) {
    return -1;
  }
  node *y = fs_make(b, x->dir);
  if (y == x) {
    return 0;
  }
  free(y->data);
  y->data = x->data;
  y->size = x->size;
  y->cap = x->cap;
  y->held = x->held;
  x->data = 0;
  host_vfs_changed(x->path, 2);
  host_vfs_changed(y->path, 1);
  host_vfs_changed(y->path, 3);
  drop(x);
  return 0;
}

int fw_vfs_list(const char *dir, char *out, int n) {
  fs_init();
  char *p = norm(dir);
  size_t pl = strlen(p);
  int total = 0, k = 0;
  if (!fs_find(p)) {
    free(p);
    return -1;
  }
  for (int b = 0; b < 1024; b++) {
    for (node *x = tab[b]; x; x = x->next) {
      if (strncmp(x->path, p, pl) || (x->path[pl] != '/' && pl != 1)) {
        continue;
      }
      const char *rest = x->path + (pl == 1 ? 1 : pl + 1);
      if (!*rest) {
        continue;
      }
      int deep = 0;
      for (const char *q = rest; *q; q++) {
        if (*q == '/') {
          deep = 1;
        }
      }
      if (deep) {
        continue;
      }
      int l = (int)strlen(rest);
      if (out && k + l + 1 < n) {
        memcpy(out + k, rest, l);
        out[k + l] = '\n';
        k += l + 1;
      }
      total += l + 1;
    }
  }
  if (out && k < n) {
    out[k] = 0;
  }
  free(p);
  return total;
}

long fw_file_read(const char *path, unsigned char **out) {
  fs_init();
  node *x = fs_find(path);
  if (!x || x->dir) {
    return -1;
  }
  *out = malloc(x->size + 1);
  if (x->held) {
    host_file_read(x->held, 0, *out, (int)x->size);
  } else {
    memcpy(*out, x->data, x->size);
  }
  (*out)[x->size] = 0;
  return x->size;
}

int fw_file_write(const char *path, const void *b, long n) {
  fs_init();
  node *x = fs_make(path, 0);
  if (x->dir) {
    return -1;
  }
  free(x->data);
  x->held = 0;
  x->data = malloc(n + 1);
  memcpy(x->data, b, n);
  x->size = x->cap = n;
  x->mtime = host_date();
  host_vfs_changed(x->path, 1);
  return 0;
}

// host: read a file back (persistence)
unsigned char *fw_vfs_data(const char *path, long *size) {
  node *x = fs_find(path);
  if (!x) {
    return 0;
  }
  fs_own(x);
  *size = x->size;
  return x->data;
}

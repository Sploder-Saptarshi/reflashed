// In-memory file system for the player: the app bundle (filled by the host before main) and the app's
// writable home (Documents, Library, tmp). POSIX file calls and stdio over it.
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>

void *malloc(size_t);
void *calloc(size_t, size_t);
void free(void *);
void *realloc(void *, size_t);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strcpy(char *, const char *);
double host_date(void);
void host_write(int fd, const void *p, int n);
// persistence hook: 1 written, 2 removed, 3 complete (a temporary file renamed, FileReference.save at its
// end)
void host_vfs_changed(const char *path, int what);
int vsnprintf(char *, size_t, const char *, va_list);

#define BUNDLE "/var/mobile/Containers/Bundle/Application/AIR/AIRApp.app"
#define HOME "/var/mobile/Containers/Data/Application/AIR"

const char *fw_bundle_path(void) {
  return BUNDLE;
}

const char *fw_documents_path(void) {
  return HOME "/Documents";
}

// a big read-only file (the movie) can stay on the page's side: held = its number there, data = 0, read in
// pieces times: ms since 1970
typedef struct node {
  char *path;
  int dir, held;
  unsigned char *data;
  long size, cap;
  double mtime, ctime;
  struct node *next;
} node;

void host_file_read(int held, double pos, void *b, int n);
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
static node *make(const char *path, int dir);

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
  node *x = make(p, 0);
  x->data = d;
  x->size = x->cap = n;
  return x;
}

static node *find(const char *path) {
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

static node *make(const char *path, int dir) {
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
    make(par, 1);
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

static void own(node *x) {  // bring a held file's bytes in, before it is changed
  if (!x->held) {
    return;
  }
  x->data = malloc(x->size + 1);
  host_file_read(x->held, 0, x->data, (int)x->size);
  x->cap = x->size;
  x->held = 0;
}

void fw_vfs_add_held(const char *path, int held, long size) {
  node *x = make(path, 0);
  free(x->data);
  x->data = 0;
  x->held = held;
  x->size = x->cap = size;
}

// host: add a bundle (or restored) file; takes ownership of data (malloc'ed)
void fw_vfs_add_file(const char *path, unsigned char *data, long size) {
  node *x = make(path, 0);
  free(x->data);
  x->held = 0;
  x->data = data;
  x->size = x->cap = size;
}

static int inited;

static void init(void) {
  if (inited) {
    return;
  }
  inited = 1;
  make(HOME "/Documents", 1);
  make(HOME "/Library/Caches", 1);
  make(HOME "/Library/Application Support", 1);
  make(HOME "/tmp", 1);
  make(BUNDLE, 1);
}

int fw_vfs_stat(const char *path, int *isdir, long *size) {
  init();
  node *x = find(path);
  if (!x) {
    return -1;
  }
  *isdir = x->dir;
  *size = x->size;
  return 0;
}

int fw_vfs_times(const char *path, double *mtime, double *ctime) {
  init();
  node *x = find(path);
  if (!x) {
    return -1;
  }
  *mtime = x->mtime;
  *ctime = x->ctime;
  return 0;
}

// host: a file the user picked
void fw_vfs_set_times(const char *path, double t) {
  node *x = find(path);
  if (x) {
    x->mtime = x->ctime = t;
  }
}

int fw_vfs_mkdir(const char *path) {
  init();
  node *x = find(path);
  if (x) {
    return x->dir ? 0 : -1;
  }
  make(path, 1);
  return 0;
}

int fw_vfs_unlink(const char *path) {
  init();
  node *x = find(path);
  if (!x) {
    return -1;
  }
  host_vfs_changed(x->path, 2);
  drop(x);
  return 0;
}

int fw_vfs_rename(const char *a, const char *b) {
  init();
  node *x = find(a);
  if (!x) {
    return -1;
  }
  node *y = make(b, x->dir);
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
  init();
  char *p = norm(dir);
  size_t pl = strlen(p);
  int total = 0, k = 0;
  if (!find(p)) {
    free(p);
    return -1;
  }
  for (int b = 0; b < 1024; b++) {
    for (node *x = tab[b]; x; x = x->next) {
      if (strncmp(x->path, p, pl) || x->path[pl] != '/' && !(pl == 1)) {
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
  init();
  node *x = find(path);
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
  init();
  node *x = make(path, 0);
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
  node *x = find(path);
  if (!x) {
    return 0;
  }
  own(x);
  *size = x->size;
  return x->data;
}

// ---- POSIX file descriptors
enum {
  O_RDONLY = 0,
  O_WRONLY = 1,
  O_RDWR = 2,
  O_APPEND = 8,
  O_CREAT = 0x200,
  O_TRUNC = 0x400,
  O_EXCL = 0x800
};

typedef struct {
  node *n;
  long pos;
  int flags, used, dirty;
} ofile;

static ofile fds[256];
int errno_val;

int *__error(void) {
  return &errno_val;
}

static int *err(void) {
  return &errno_val;
}

#define ENOENT 2
#define EBADF 9
#define EEXIST 17
#define EISDIR 21

void host_random(void *p, int n);
static node randomDev = {"/dev/random", 0, 0, 0, 0, 0, 0, 0, 0};

int open(const char *path, int flags, ...) {
  // random devices: reads come from crypto.getRandomValues
  if (!strcmp(path, "/dev/random") || !strcmp(path, "/dev/urandom")) {
    for (int fd = 3; fd < 256; fd++) {
      if (!fds[fd].used) {
        fds[fd] = (ofile){&randomDev, 0, flags, 1, 0};
        return fd;
      }
    }
    return -1;
  }
  init();
  node *x = find(path);
  if (!x) {
    if (!(flags & O_CREAT)) {
      *err() = ENOENT;
      return -1;
    }
    x = make(path, 0);
  } else if ((flags & O_CREAT) && (flags & O_EXCL)) {
    *err() = EEXIST;
    return -1;
  }
  if (x->dir && (flags & 3)) {
    *err() = EISDIR;
    return -1;
  }
  if (flags & O_TRUNC) {
    own(x);
    x->size = 0;
    x->mtime = host_date();
  }
  for (int fd = 3; fd < 256; fd++) {
    if (!fds[fd].used) {
      fds[fd] = (ofile){x, (flags & O_APPEND) ? x->size : 0, flags, 1, 0};
      return fd;
    }
  }
  return -1;
}

int _open(const char *path, int flags, int mode) {
  (void)mode;
  return open(path, flags);
}

static ofile *F(int fd) {
  return fd >= 3 && fd < 256 && fds[fd].used ? &fds[fd] : 0;
}

long read(int fd, void *b, size_t n) {
  ofile *f = F(fd);
  if (!f) {
    *err() = EBADF;
    return -1;
  }
  if (f->n == &randomDev) {
    for (size_t i = 0; i < n; i += 65536) {
      host_random((char *)b + i, (int)(n - i < 65536 ? n - i : 65536));
    }
    return (long)n;
  }
  long left = f->n->size - f->pos;
  if (left <= 0) {
    return 0;
  }
  if ((long)n > left) {
    n = left;
  }
  if (f->n->held) {
    host_file_read(f->n->held, f->pos, b, (int)n);
  } else {
    memcpy(b, f->n->data + f->pos, n);
  }
  f->pos += n;
  return (long)n;
}

long _read(int fd, void *b, size_t n) {
  return read(fd, b, n);
}

long write(int fd, const void *b, size_t n) {
  if (fd == 1 || fd == 2) {
    host_write(fd, b, (int)n);
    return (long)n;
  }
  ofile *f = F(fd);
  if (!f) {
    *err() = EBADF;
    return -1;
  }
  node *x = f->n;
  own(x);
  if (f->flags & O_APPEND) {
    f->pos = x->size;
  }
  long end = f->pos + (long)n;
  if (end > x->cap) {
    long c = x->cap ? x->cap * 2 : 256;
    while (c < end) {
      c *= 2;
    }
    x->data = realloc(x->data, c);
    x->cap = c;
  }
  if (f->pos > x->size) {
    memset(x->data + x->size, 0, f->pos - x->size);
  }
  memcpy(x->data + f->pos, b, n);
  f->pos = end;
  if (end > x->size) {
    x->size = end;
  }
  f->dirty = 1;
  x->mtime = host_date();
  return (long)n;
}

long _write(int fd, const void *b, size_t n) {
  return write(fd, b, n);
}

_Bool reflashed_sock_close(int fd);  // sock.c

int close(int fd) {
  if (reflashed_sock_close(fd)) {
    return 0;
  }
  ofile *f = F(fd);
  if (!f) {
    return -1;
  }
  if (f->dirty) {
    host_vfs_changed(f->n->path, 1);
  }
  f->used = 0;
  return 0;
}

int _close(int fd) {
  return close(fd);
}

long long lseek(int fd, long long off, int whence) {
  ofile *f = F(fd);
  if (!f) {
    *err() = EBADF;
    return -1;
  }
  long np = whence == 0 ? (long)off : whence == 1 ? f->pos + (long)off : f->n->size + (long)off;
  if (np < 0) {
    return -1;
  }
  f->pos = np;
  return np;
}

int ftruncate(int fd, long long len) {
  ofile *f = F(fd);
  if (!f) {
    return -1;
  }
  node *x = f->n;
  own(x);
  if (len > x->cap) {
    x->data = realloc(x->data, len);
    x->cap = len;
  }
  if (len > x->size) {
    memset(x->data + x->size, 0, len - x->size);
  }
  x->size = (long)len;
  f->dirty = 1;
  return 0;
}

int fsync(int fd) {
  ofile *f = F(fd);
  if (f && f->dirty) {
    host_vfs_changed(f->n->path, 1);
    f->dirty = 0;
  }
  return 0;
}

int _fsync(int fd) {
  return fsync(fd);
}

// Darwin struct stat (armv7, 64-bit inodes): only the fields AIR reads are set
struct dstat {
  uint32_t st_dev;
  uint16_t st_mode, st_nlink;
  uint64_t st_ino;
  uint32_t st_uid, st_gid, st_rdev;
  long st_atime, st_atimensec, st_mtime, st_mtimensec, st_ctime, st_ctimensec, st_btime, st_btimensec;
  long long st_size, st_blocks;
  int32_t st_blksize;
  uint32_t st_flags, st_gen;
  int32_t st_lspare;
  long long st_qspare[2];
};

static int fill(node *x, struct dstat *s) {
  memset(s, 0, sizeof *s);
  s->st_mode = x->dir ? 040755 : 0100644;
  s->st_nlink = 1;
  s->st_size = x->size;
  s->st_blksize = 4096;
  s->st_blocks = (x->size + 511) / 512;
  s->st_ino = (uint64_t)(uintptr_t)x;
  s->st_mtime = s->st_atime = (long)(x->mtime / 1000);
  s->st_mtimensec = s->st_atimensec = (long)((x->mtime - s->st_mtime * 1000.0) * 1e6);
  s->st_ctime = s->st_btime = (long)(x->ctime / 1000);
  s->st_ctimensec = s->st_btimensec = (long)((x->ctime - s->st_ctime * 1000.0) * 1e6);
  return 0;
}

int stat(const char *p, struct dstat *s) {
  init();
  node *x = find(p);
  if (!x) {
    *err() = ENOENT;
    return -1;
  }
  return fill(x, s);
}

int lstat(const char *p, struct dstat *s) {
  return stat(p, s);
}

int fstat(int fd, struct dstat *s) {
  ofile *f = F(fd);
  if (!f) {
    *err() = EBADF;
    return -1;
  }
  return fill(f->n, s);
}

int stat64(const char *p, struct dstat *s) {
  return stat(p, s);
}

int lstat64(const char *p, struct dstat *s) {
  return stat(p, s);
}

int fstat64(int fd, struct dstat *s) {
  return fstat(fd, s);
}

int _lstat(const char *p, struct dstat *s) {
  return stat(p, s);
}

int access(const char *p, int m) {
  (void)m;
  init();
  if (find(p)) {
    return 0;
  }
  *err() = ENOENT;
  return -1;
}

int mkdir(const char *p, int m) {
  (void)m;
  init();
  if (find(p)) {
    *err() = EEXIST;
    return -1;
  }
  make(p, 1);
  return 0;
}

int rmdir(const char *p) {
  return fw_vfs_unlink(p);
}

int unlink(const char *p) {
  return fw_vfs_unlink(p);
}

int remove(const char *p) {
  return fw_vfs_unlink(p);
}

int rename(const char *a, const char *b) {
  return fw_vfs_rename(a, b);
}

int symlink(const char *a, const char *b) {
  (void)a;
  (void)b;
  return -1;
}

long readlink(const char *p, char *b, size_t n) {
  (void)p;
  (void)b;
  (void)n;
  return -1;
}

char *realpath(const char *p, char *out) {
  char *n = norm(p);
  if (!out) {
    return n;
  }
  strcpy(out, n);
  free(n);
  return out;
}

char *getcwd(char *b, size_t n) {
  const char *d = HOME "/Documents";
  size_t l = strlen(d);
  if (l + 1 > n) {
    return 0;
  }
  memcpy(b, d, l + 1);
  return b;
}

int chdir(const char *p) {
  (void)p;
  return 0;
}

int chmod(const char *p, int m) {
  (void)p;
  (void)m;
  return 0;
}

int utimes(const char *p, const void *t) {
  (void)p;
  (void)t;
  return 0;
}

int mkstemp(char *tmpl) {
  static int k;
  size_t n = strlen(tmpl);
  for (size_t i = n; i > 0 && tmpl[i - 1] == 'X'; i--) {
    tmpl[i - 1] = '0' + (k++ % 10);
  }
  return open(tmpl, O_RDWR | O_CREAT | O_EXCL);
}

char *mkdtemp(char *tmpl) {
  static int k;
  size_t n = strlen(tmpl);
  for (size_t i = n; i > 0 && tmpl[i - 1] == 'X'; i--) {
    tmpl[i - 1] = 'a' + (k++ % 26);
  }
  mkdir(tmpl, 0700);
  return tmpl;
}

// directories: Darwin struct dirent (64-bit inode layout)
struct ddirent {
  uint64_t d_ino, d_seekoff;
  uint16_t d_reclen, d_namlen;
  uint8_t d_type;
  char d_name[1024];
};

typedef struct {
  char *names;
  int pos, len;
  struct ddirent ent;
  char path[1];
} DIR_;

DIR_ *opendir(const char *p) {
  int n = fw_vfs_list(p, 0, 0);
  if (n < 0) {
    *err() = ENOENT;
    return 0;
  }
  size_t pl = strlen(p);
  DIR_ *d = calloc(1, sizeof(DIR_) + pl + 1);
  strcpy(d->path, p);
  d->names = malloc(n + 1);
  fw_vfs_list(p, d->names, n + 1);
  d->len = n;
  return d;
}

DIR_ *_opendir(const char *p) {
  return opendir(p);
}

struct ddirent *readdir(DIR_ *d) {
  if (!d || d->pos >= d->len) {
    return 0;
  }
  char *s = d->names + d->pos;
  int l = 0;
  while (s[l] && s[l] != '\n') {
    l++;
  }
  d->pos += l + 1;
  memset(&d->ent, 0, sizeof d->ent);
  memcpy(d->ent.d_name, s, l);
  d->ent.d_namlen = (uint16_t)l;
  d->ent.d_reclen = sizeof d->ent;
  char full[1200];
  size_t pl = strlen(d->path);
  memcpy(full, d->path, pl);
  full[pl] = '/';
  memcpy(full + pl + 1, s, l);
  full[pl + 1 + l] = 0;
  node *x = find(full);
  d->ent.d_type = x && x->dir ? 4 : 8;
  d->ent.d_ino = (uint64_t)(uintptr_t)x;
  return &d->ent;
}

struct ddirent *_readdir(DIR_ *d) {
  return readdir(d);
}

int closedir(DIR_ *d) {
  if (d) {
    free(d->names);
    free(d);
  }
  return 0;
}

int _closedir(DIR_ *d) {
  return closedir(d);
}

// ---- stdio over descriptors (Darwin FILE is opaque to AIR's code: it calls the functions)
typedef struct vfile {
  int fd, eof, err, ungot;
} vfile;

static vfile f_out = {1}, f_errv = {2}, f_in = {0};
vfile *__stdoutp = &f_out, *__stderrp = &f_errv, *__stdinp = &f_in;

static int mode_flags(const char *m) {
  int plus = 0;
  for (const char *q = m; *q; q++) {
    if (*q == '+') {
      plus = 1;
    }
  }
  if (m[0] == 'r') {
    return plus ? O_RDWR : O_RDONLY;
  }
  if (m[0] == 'w') {
    return (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC;
  }
  return (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_APPEND;
}

vfile *fopen(const char *p, const char *m) {
  int fd = open(p, mode_flags(m));
  if (fd < 0) {
    return 0;
  }
  vfile *f = calloc(1, sizeof *f);
  f->fd = fd;
  f->ungot = -1;
  return f;
}

vfile *_fopen(const char *p, const char *m) {
  return fopen(p, m);
}

vfile *fdopen(int fd, const char *m) {
  (void)m;
  vfile *f = calloc(1, sizeof *f);
  f->fd = fd;
  f->ungot = -1;
  return f;
}

vfile *freopen(const char *p, const char *m, vfile *f) {
  if (f && f->fd > 2) {
    close(f->fd);
  }
  int fd = open(p, mode_flags(m));
  if (fd < 0) {
    return 0;
  }
  if (!f) {
    f = calloc(1, sizeof *f);
  }
  f->fd = fd;
  f->eof = 0;
  f->ungot = -1;
  return f;
}

vfile *_freopen(const char *p, const char *m, vfile *f) {
  return freopen(p, m, f);
}

int fclose(vfile *f) {
  if (!f) {
    return -1;
  }
  if (f->fd > 2) {
    close(f->fd);
  }
  if (f != &f_out && f != &f_errv && f != &f_in) {
    free(f);
  }
  return 0;
}

size_t fread(void *b, size_t a, size_t c, vfile *f) {
  if (!f || !a) {
    return 0;
  }
  long n = read(f->fd, b, a * c);
  if (n <= 0) {
    f->eof = 1;
    return 0;
  }
  if ((size_t)n < a * c) {
    f->eof = 1;
  }
  return (size_t)n / a;
}

size_t fwrite(const void *b, size_t a, size_t c, vfile *f) {
  if (!f) {
    return 0;
  }
  long n = write(f->fd, b, a * c);
  return n < 0 ? 0 : (size_t)n / (a ? a : 1);
}

size_t _fwrite(const void *b, size_t a, size_t c, vfile *f) {
  return fwrite(b, a, c, f);
}

int fseek(vfile *f, long off, int w) {
  if (!f) {
    return -1;
  }
  f->eof = 0;
  return lseek(f->fd, off, w) < 0 ? -1 : 0;
}

int fseeko(vfile *f, long long off, int w) {
  return fseek(f, (long)off, w);
}

long ftell(vfile *f) {
  return f ? (long)lseek(f->fd, 0, 1) : -1;
}

long long ftello(vfile *f) {
  return ftell(f);
}

void rewind(vfile *f) {
  fseek(f, 0, 0);
}

int feof(vfile *f) {
  return f && f->eof;
}

int ferror(vfile *f) {
  return f && f->err;
}

void clearerr(vfile *f) {
  if (f) {
    f->eof = f->err = 0;
  }
}

int fileno(vfile *f) {
  return f ? f->fd : -1;
}

int fflush(vfile *f) {
  if (f && f->fd > 2) {
    fsync(f->fd);
  }
  return 0;
}

int fgetc(vfile *f) {
  unsigned char c;
  return fread(&c, 1, 1, f) == 1 ? c : -1;
}

int getc(vfile *f) {
  return fgetc(f);
}

int fputc(int c, vfile *f) {
  unsigned char ch = (unsigned char)c;
  return fwrite(&ch, 1, 1, f) == 1 ? c : -1;
}

int putc(int c, vfile *f) {
  return fputc(c, f);
}

int fputs(const char *s, vfile *f) {
  return fwrite(s, 1, strlen(s), f) ? 0 : -1;
}

int _fputs(const char *s, vfile *f) {
  return fputs(s, f);
}

int puts(const char *s) {
  fputs(s, &f_out);
  return fputc('\n', &f_out);
}

int putchar(int c) {
  return fputc(c, &f_out);
}

char *fgets(char *b, int n, vfile *f) {
  int k = 0;
  while (k < n - 1) {
    int c = fgetc(f);
    if (c < 0) {
      break;
    }
    b[k++] = (char)c;
    if (c == '\n') {
      break;
    }
  }
  if (!k) {
    return 0;
  }
  b[k] = 0;
  return b;
}

int vfprintf(vfile *f, const char *fmt, va_list ap) {
  char b[4096];
  int n = vsnprintf(b, sizeof b, fmt, ap);
  fwrite(b, 1, n < (int)sizeof b ? n : (int)sizeof b - 1, f);
  return n;
}

int fprintf(vfile *f, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int n = vfprintf(f, fmt, ap);
  va_end(ap);
  return n;
}

int setvbuf(vfile *f, char *b, int m, size_t s) {
  (void)f;
  (void)b;
  (void)m;
  (void)s;
  return 0;
}

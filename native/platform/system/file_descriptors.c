// POSIX file descriptors, over the in-memory file system.
#include "file_system.h"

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
  fs_init();
  node *x = fs_find(path);
  if (!x) {
    if (!(flags & O_CREAT)) {
      errno_val = ENOENT;
      return -1;
    }
    x = fs_make(path, 0);
  } else if ((flags & O_CREAT) && (flags & O_EXCL)) {
    errno_val = EEXIST;
    return -1;
  }
  if (x->dir && (flags & 3)) {
    errno_val = EISDIR;
    return -1;
  }
  if (flags & O_TRUNC) {
    fs_own(x);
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
    errno_val = EBADF;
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
    errno_val = EBADF;
    return -1;
  }
  node *x = f->n;
  fs_own(x);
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

_Bool reflashed_sock_close(int fd);  // sockets.c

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
    errno_val = EBADF;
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
  fs_own(x);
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
  fs_init();
  node *x = fs_find(p);
  if (!x) {
    errno_val = ENOENT;
    return -1;
  }
  return fill(x, s);
}

int _lstat(const char *p, struct dstat *s) {
  return stat(p, s);
}

int mkdir(const char *p, int m) {
  (void)m;
  fs_init();
  if (fs_find(p)) {
    errno_val = EEXIST;
    return -1;
  }
  fs_make(p, 1);
  return 0;
}

int rmdir(const char *p) {
  return fw_vfs_unlink(p);
}

int unlink(const char *p) {
  return fw_vfs_unlink(p);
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
    errno_val = ENOENT;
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
  node *x = fs_find(full);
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

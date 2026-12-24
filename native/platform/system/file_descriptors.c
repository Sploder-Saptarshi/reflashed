// POSIX file descriptors, over the in-memory file system. Darwin's names with an underscore are what armv7
// code calls.
#include "file_system.h"

typedef struct {
  File *file;
  long position;
  int flags;
  _Bool is_open, is_changed;
} Descriptor;

enum { FIRST_FD = 3, MAX_FDS = 256, STDOUT = 1, STDERR = 2, FIRST_CAPACITY = 256, MAX_RANDOM = 65536 };

enum { SEEK_SET = 0, SEEK_CUR = 1 };

static Descriptor descriptors[MAX_FDS];
static File random_device = {.path = "/dev/random"};

int errno_val;

void host_random(void *to, int length);  // crypto.getRandomValues: MAX_RANDOM at most
_Bool reflashed_sock_close(int fd);  // sockets.c: whether it was a socket

int *__error(void) {
  return &errno_val;
}

static int fail(int error) {
  errno_val = error;
  return -1;
}

static Descriptor *descriptor(int fd) {
  return fd >= FIRST_FD && fd < MAX_FDS && descriptors[fd].is_open ? &descriptors[fd] : NULL;
}

static int new_descriptor(File *file, int flags) {
  for (int fd = FIRST_FD; fd < MAX_FDS; fd++) {
    if (!descriptors[fd].is_open) {
      long position = flags & O_APPEND ? file->size : 0;
      descriptors[fd] = (Descriptor){.file = file, .position = position, .flags = flags, .is_open = 1};
      return fd;
    }
  }
  return -1;
}

int open(const char *path, int flags, ...) {
  if (!strcmp(path, "/dev/random") || !strcmp(path, "/dev/urandom")) {
    return new_descriptor(&random_device, flags);
  }
  File *file = reflashed_file_find(path);
  if (!file) {
    if (!(flags & O_CREAT)) {
      return fail(ENOENT);
    }
    file = reflashed_file_make(path, 0);
  } else if ((flags & O_CREAT) && (flags & O_EXCL)) {
    return fail(EEXIST);
  }
  if (file->is_folder && (flags & (O_WRONLY | O_RDWR))) {
    return fail(EISDIR);
  }
  if (flags & O_TRUNC) {
    reflashed_file_own(file);
    file->size = 0;
    file->modified = host_date();
  }
  return new_descriptor(file, flags);
}

int _open(const char *path, int flags, int mode) {
  (void)mode;
  return open(path, flags);
}

static void read_random(char *to, size_t size) {
  for (size_t done = 0; done < size; done += MAX_RANDOM) {
    size_t left = size - done;
    host_random(to + done, left < MAX_RANDOM ? (int)left : MAX_RANDOM);
  }
}

long read(int fd, void *to, size_t size) {
  Descriptor *from = descriptor(fd);
  if (!from) {
    return fail(EBADF);
  }
  if (from->file == &random_device) {
    read_random(to, size);
    return (long)size;
  }
  long left = from->file->size - from->position;
  if (left <= 0) {
    return 0;
  }
  long length = (long)size > left ? left : (long)size;
  reflashed_file_read(from->file, from->position, to, length);
  from->position += length;
  return length;
}

long _read(int fd, void *to, size_t size) {
  return read(fd, to, size);
}

static void grow_to(File *file, long size) {
  if (size <= file->capacity) {
    return;
  }
  long capacity = file->capacity ? file->capacity * 2 : FIRST_CAPACITY;
  while (capacity < size) {
    capacity *= 2;
  }
  file->data = realloc(file->data, capacity);
  file->capacity = capacity;
}

long write(int fd, const void *from, size_t size) {
  if (fd == STDOUT || fd == STDERR) {
    host_write(fd, from, (int)size);
    return (long)size;
  }
  Descriptor *to = descriptor(fd);
  if (!to) {
    return fail(EBADF);
  }
  File *file = to->file;
  reflashed_file_own(file);
  if (to->flags & O_APPEND) {
    to->position = file->size;
  }
  long end = to->position + (long)size;
  grow_to(file, end);
  if (to->position > file->size) {
    memset(file->data + file->size, 0, to->position - file->size);
  }
  memcpy(file->data + to->position, from, size);
  to->position = end;
  if (end > file->size) {
    file->size = end;
  }
  file->modified = host_date();
  to->is_changed = 1;
  return (long)size;
}

long _write(int fd, const void *from, size_t size) {
  return write(fd, from, size);
}

int fsync(int fd) {
  Descriptor *changed = descriptor(fd);
  if (changed && changed->is_changed) {
    host_vfs_changed(changed->file->path, WRITTEN);
    changed->is_changed = 0;
  }
  return 0;
}

int close(int fd) {
  if (reflashed_sock_close(fd)) {
    return 0;
  }
  Descriptor *closed = descriptor(fd);
  if (!closed) {
    return -1;
  }
  fsync(fd);
  closed->is_open = 0;
  return 0;
}

int _close(int fd) {
  return close(fd);
}

long long lseek(int fd, long long offset, int whence) {
  Descriptor *moved = descriptor(fd);
  if (!moved) {
    return fail(EBADF);
  }
  long from = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? moved->position : moved->file->size;
  long position = from + (long)offset;
  if (position < 0) {
    return -1;
  }
  moved->position = position;
  return position;
}

int ftruncate(int fd, long long size) {
  Descriptor *cut = descriptor(fd);
  if (!cut) {
    return -1;
  }
  File *file = cut->file;
  reflashed_file_own(file);
  grow_to(file, (long)size);
  if (size > file->size) {
    memset(file->data + file->size, 0, size - file->size);
  }
  file->size = (long)size;
  cut->is_changed = 1;
  return 0;
}

// Darwin's struct stat (armv7, 64-bit inodes): only the fields AIR reads are set
typedef struct {
  long seconds, nanoseconds;
} TimeSpec;

struct stat {
  uint32_t st_dev;
  uint16_t st_mode, st_nlink;
  uint64_t st_ino;
  uint32_t st_uid, st_gid, st_rdev;
  TimeSpec st_atime, st_mtime, st_ctime, st_btime;
  long long st_size, st_blocks;
  int32_t st_blksize;
  uint32_t st_flags, st_gen;
  int32_t st_lspare;
  long long st_qspare[2];
};

enum { FOLDER_MODE = 040755, FILE_MODE = 0100644, BLOCK = 512, PAGE = 4096 };

static TimeSpec time_spec(double ms) {
  long seconds = (long)(ms / 1000);
  return (TimeSpec){seconds, (long)((ms - seconds * 1000.0) * 1e6)};
}

int stat(const char *path, struct stat *result) {
  const File *file = reflashed_file_find(path);
  if (!file) {
    return fail(ENOENT);
  }
  TimeSpec modified = time_spec(file->modified), created = time_spec(file->created);
  *result = (struct stat){
      .st_mode = file->is_folder ? FOLDER_MODE : FILE_MODE,
      .st_nlink = 1,
      .st_ino = (uint64_t)(uintptr_t)file,
      .st_atime = modified,
      .st_mtime = modified,
      .st_ctime = created,
      .st_btime = created,
      .st_size = file->size,
      .st_blocks = (file->size + BLOCK - 1) / BLOCK,
      .st_blksize = PAGE,
  };
  return 0;
}

int _lstat(const char *path, struct stat *result) {
  return stat(path, result);
}

int unlink(const char *path) {
  return fw_vfs_unlink(path);
}

// There are no links
int symlink(const char *target, const char *path) {
  (void)target;
  (void)path;
  return -1;
}

long readlink(const char *path, char *target, size_t size) {
  (void)path;
  (void)target;
  (void)size;
  return -1;
}

int mkstemp(char *template) {
  static int count;
  for (size_t i = strlen(template); i > 0 && template[i - 1] == 'X'; i--) {
    template[i - 1] = (char)('0' + count++ % 10);
  }
  return open(template, O_RDWR | O_CREAT | O_EXCL);
}

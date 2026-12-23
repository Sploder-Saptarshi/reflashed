// The in-memory file system (file_system.c), as file_descriptors.c and stdio.c see it.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>

void *malloc(size_t);
void *calloc(size_t, size_t);
void free(void *);
void *realloc(void *, size_t);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strcpy(char *, const char *);
int vsnprintf(char *, size_t, const char *, va_list);

double host_date(void);  // ms since 1970
void host_write(int fd, const void *p, int n);
void host_file_read(int held, double pos, void *b, int n);
// persistence: 1 written, 2 removed, 3 complete (a temporary file renamed, FileReference.save at its end)
void host_vfs_changed(const char *path, int what);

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

void fs_init(void);
node *fs_find(const char *path);
node *fs_make(const char *path, int dir);
void fs_own(node *x);  // brings a held file's bytes in, before it is changed
int fw_vfs_unlink(const char *path);
int fw_vfs_list(const char *dir, char *out, int n);

// ---- file_descriptors.c
extern int errno_val;

enum {
  O_RDONLY = 0,
  O_WRONLY = 1,
  O_RDWR = 2,
  O_APPEND = 8,
  O_CREAT = 0x200,
  O_TRUNC = 0x400,
  O_EXCL = 0x800
};

int open(const char *path, int flags, ...);
long read(int fd, void *b, size_t n);
long write(int fd, const void *b, size_t n);
int close(int fd);
int fsync(int fd);

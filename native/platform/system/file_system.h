// The in-memory file system: the app's bundle, which the host fills before main, and the app's writable home
// (Documents, Library, tmp).
//   file_system.c       the files, and what the page and the Foundation classes call (fw_vfs_*)
//   web_files.c         files the bundle lacks, fetched from next to the movie
//   file_descriptors.c  POSIX: open, read, write, stat, ...
//   folders.c           POSIX: opendir, mkdir, ...
//   stdio.c             fopen, fprintf, ...
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>

#define BUNDLE "/var/mobile/Containers/Bundle/Application/AIR/AIRApp.app"
#define HOME "/var/mobile/Containers/Data/Application/AIR"

void *malloc(size_t);
void *calloc(size_t, size_t);
void free(void *);
void *realloc(void *, size_t);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strchr(const char *, int);
char *strcpy(char *, const char *);
char *strdup(const char *);
int vsnprintf(char *, size_t, const char *, va_list);

double host_date(void);  // ms since 1970
void host_write(int fd, const void *text, int length);
void host_file_read(int held, double position, void *to, int length);

// What host_vfs_changed is told, to keep files for the next visit
enum {
  WRITTEN = 1,
  REMOVED = 2,
  COMPLETE = 3
};  // COMPLETE: a temporary file renamed, FileReference.save at its end

void host_vfs_changed(const char *path, int what);

typedef struct File {
  char *path;
  _Bool is_folder;
  int held;  // its number on the page's side, where a big read-only file (the movie) can stay: then it has no
             // data
  unsigned char *data;
  long size, capacity;
  double modified, created;  // ms since 1970
  struct File *next;
} File;

File *reflashed_file_find(const char *path);
File *reflashed_file_make(const char *path, _Bool is_folder);  // or the one that is there
void reflashed_file_read(const File *file, long position, void *to, long length);
void reflashed_file_own(File *file);  // brings a held file's bytes in, before it is changed
void reflashed_file_set_data(File *file, unsigned char *data, long size);  // which was malloc'ed
int fw_vfs_unlink(const char *path);
int fw_vfs_mkdir(const char *path);
int fw_vfs_list(const char *folder, char *names, int size);

// web_files.c
File *reflashed_file_fetch(const char *path);

// ---- file_descriptors.c
extern int errno_val;

enum { ENOENT = 2, EBADF = 9, EEXIST = 17, EISDIR = 21 };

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
long read(int fd, void *to, size_t size);
long write(int fd, const void *from, size_t size);
int close(int fd);
int fsync(int fd);

// POSIX's functions for folders, over the in-memory file system
#include "file_system.h"

// Darwin's struct dirent (64-bit inode layout)
struct dirent {
  uint64_t d_ino, d_seekoff;
  uint16_t d_reclen, d_namlen;
  uint8_t d_type;
  char d_name[1024];
};

enum { DT_DIR = 4, DT_REG = 8 };

typedef struct {
  char *names, *next;  // each with a line's end
  struct dirent entry;
  char path[];
} DIR;

int snprintf(char *, size_t, const char *, ...);

int mkdir(const char *path, int mode) {
  (void)mode;
  if (reflashed_file_find(path)) {
    errno_val = EEXIST;
    return -1;
  }
  return fw_vfs_mkdir(path);
}

int rmdir(const char *path) {
  return fw_vfs_unlink(path);
}

char *mkdtemp(char *template) {
  static int count;
  for (size_t i = strlen(template); i > 0 && template[i - 1] == 'X'; i--) {
    template[i - 1] = (char)('a' + count++ % 26);
  }
  mkdir(template, 0700);
  return template;
}

DIR *opendir(const char *path) {
  int size = fw_vfs_list(path, NULL, 0);
  if (size < 0) {
    errno_val = ENOENT;
    return NULL;
  }
  DIR *folder = calloc(1, sizeof *folder + strlen(path) + 1);
  strcpy(folder->path, path);
  folder->names = folder->next = malloc(size + 1);
  folder->names[0] = 0;
  fw_vfs_list(path, folder->names, size + 1);
  return folder;
}

DIR *_opendir(const char *path) {
  return opendir(path);
}

struct dirent *readdir(DIR *folder) {
  char *end = folder ? strchr(folder->next, '\n') : NULL;
  if (!end) {
    return NULL;
  }
  *end = 0;
  char path[1200];
  snprintf(path, sizeof path, "%s/%s", folder->path, folder->next);
  const File *file = reflashed_file_find(path);
  folder->entry = (struct dirent){
      .d_ino = (uint64_t)(uintptr_t)file,
      .d_reclen = sizeof folder->entry,
      .d_namlen = (uint16_t)strlen(folder->next),
      .d_type = file && file->is_folder ? DT_DIR : DT_REG,
  };
  snprintf(folder->entry.d_name, sizeof folder->entry.d_name, "%s", folder->next);
  folder->next = end + 1;
  return &folder->entry;
}

struct dirent *_readdir(DIR *folder) {
  return readdir(folder);
}

int closedir(DIR *folder) {
  if (folder) {
    free(folder->names);
    free(folder);
  }
  return 0;
}

int _closedir(DIR *folder) {
  return closedir(folder);
}

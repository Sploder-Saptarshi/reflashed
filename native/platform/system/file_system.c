#include "file_system.h"

enum { BUCKETS = 1024 };

static File *files[BUCKETS];

int fw_vfs_trace;  // set by the host: log each lookup of a path that does not exist
void host_log(const char *text, int length);
int snprintf(char *, size_t, const char *, ...);

const char *fw_bundle_path(void) {
  return BUNDLE;
}

const char *fw_documents_path(void) {
  return HOME "/Documents";
}

// FNV-1a
static File **bucket_of(const char *path) {
  unsigned hash = 2166136261u;
  for (; *path; path++) {
    hash = (hash ^ (unsigned char)*path) * 16777619u;
  }
  return &files[hash % BUCKETS];
}

// Without //, /./, /../ and a slash at the end; malloc'ed
static char *canonical(const char *path) {
  char *result = malloc(strlen(path) + 2);
  size_t length = 0;
  while (*path) {
    const char *end = path;
    while (*end && *end != '/') {
      end++;
    }
    size_t size = end - path;
    _Bool is_same = !size || (size == 1 && path[0] == '.');
    _Bool is_parent = size == 2 && path[0] == '.' && path[1] == '.';
    if (is_parent) {
      while (length && result[--length] != '/') {
      }
    } else if (!is_same) {
      result[length++] = '/';
      memcpy(result + length, path, size);
      length += size;
    }
    path = *end ? end + 1 : end;
  }
  if (!length) {
    result[length++] = '/';
  }
  result[length] = 0;
  return result;
}

static File *look_up(const char *canonical_path) {
  File *file = *bucket_of(canonical_path);
  while (file && strcmp(file->path, canonical_path)) {
    file = file->next;
  }
  return file;
}

static void make_parent(const char *canonical_path) {
  char *parent = strdup(canonical_path);
  size_t length = strlen(parent);
  while (length > 1 && parent[length - 1] != '/') {
    length--;
  }
  if (length > 1) {
    parent[length - 1] = 0;
    reflashed_file_make(parent, 1);
  }
  free(parent);
}

File *reflashed_file_make(const char *path, _Bool is_folder) {
  char *own_path = canonical(path);
  File *file = look_up(own_path);
  if (file) {
    free(own_path);
    return file;
  }
  File **bucket = bucket_of(own_path);
  file = calloc(1, sizeof *file);
  file->path = own_path;
  file->is_folder = is_folder;
  file->modified = file->created = host_date();
  file->next = *bucket;
  *bucket = file;
  make_parent(own_path);
  return file;
}

static void make_first_folders(void) {
  static _Bool made;
  if (made) {
    return;
  }
  made = 1;
  reflashed_file_make(HOME "/Documents", 1);
  reflashed_file_make(HOME "/Library/Caches", 1);
  reflashed_file_make(HOME "/Library/Application Support", 1);
  reflashed_file_make(HOME "/tmp", 1);
  reflashed_file_make(BUNDLE, 1);
}

static void log_missing(const char *path) {
  char line[600];
  int length = snprintf(line, sizeof line, "[vfs] no such path: %s", path);
  host_log(line, length < (int)sizeof line ? length : (int)sizeof line - 1);
}

File *reflashed_file_find(const char *path) {
  make_first_folders();
  char *canonical_path = canonical(path);
  File *file = look_up(canonical_path);
  if (!file) {
    file = reflashed_file_fetch(canonical_path);
  }
  if (!file && fw_vfs_trace) {
    log_missing(path);
  }
  free(canonical_path);
  return file;
}

static void forget(File *file) {
  File **link = bucket_of(file->path);
  while (*link != file) {
    link = &(*link)->next;
  }
  *link = file->next;
  free(file->path);
  free(file->data);
  free(file);
}

void reflashed_file_read(const File *file, long position, void *to, long length) {
  if (file->held) {
    host_file_read(file->held, (double)position, to, (int)length);
  } else {
    memcpy(to, file->data + position, length);
  }
}

void reflashed_file_own(File *file) {
  if (file->held) {
    unsigned char *data = malloc(file->size + 1);
    reflashed_file_read(file, 0, data, file->size);
    reflashed_file_set_data(file, data, file->size);
  }
}

void reflashed_file_set_data(File *file, unsigned char *data, long size) {
  free(file->data);
  file->data = data;
  file->size = file->capacity = size;
  file->held = 0;
}

// ---- For the host

// A file of the bundle, or one kept from another visit. data was malloc'ed, and is the file's from now on
void fw_vfs_add_file(const char *path, unsigned char *data, long size) {
  reflashed_file_set_data(reflashed_file_make(path, 0), data, size);
}

void fw_vfs_add_held(const char *path, int held, long size) {
  File *file = reflashed_file_make(path, 0);
  reflashed_file_set_data(file, NULL, size);
  file->held = held;
}

// Of a file the user picked
void fw_vfs_set_times(const char *path, double time) {
  File *file = reflashed_file_find(path);
  if (file) {
    file->modified = file->created = time;
  }
}

unsigned char *fw_vfs_data(const char *path, long *size) {
  File *file = reflashed_file_find(path);
  if (!file) {
    return NULL;
  }
  reflashed_file_own(file);
  *size = file->size;
  return file->data;
}

// ---- For the Foundation classes. -1: it could not be done

int fw_vfs_stat(const char *path, int *is_folder, long *size) {
  const File *file = reflashed_file_find(path);
  if (!file) {
    return -1;
  }
  *is_folder = file->is_folder;
  *size = file->size;
  return 0;
}

int fw_vfs_times(const char *path, double *modified, double *created) {
  const File *file = reflashed_file_find(path);
  if (!file) {
    return -1;
  }
  *modified = file->modified;
  *created = file->created;
  return 0;
}

int fw_vfs_mkdir(const char *path) {
  const File *file = reflashed_file_find(path);
  if (!file) {
    file = reflashed_file_make(path, 1);
  }
  return file->is_folder ? 0 : -1;
}

int fw_vfs_unlink(const char *path) {
  File *file = reflashed_file_find(path);
  if (!file) {
    return -1;
  }
  host_vfs_changed(file->path, REMOVED);
  forget(file);
  return 0;
}

int fw_vfs_rename(const char *from, const char *to) {
  File *file = reflashed_file_find(from);
  if (!file) {
    return -1;
  }
  File *renamed = reflashed_file_make(to, file->is_folder);
  if (renamed == file) {
    return 0;
  }
  free(renamed->data);
  renamed->data = file->data;
  renamed->size = file->size;
  renamed->capacity = file->capacity;
  renamed->held = file->held;
  file->data = NULL;
  host_vfs_changed(file->path, REMOVED);
  host_vfs_changed(renamed->path, WRITTEN);
  host_vfs_changed(renamed->path, COMPLETE);
  forget(file);
  return 0;
}

// The file's name when it is right in the folder, else NULL
static const char *name_in(const File *file, const char *folder, size_t folder_length) {
  if (strncmp(file->path, folder, folder_length)) {
    return NULL;
  }
  const char *name = file->path + folder_length;
  _Bool is_root = folder_length == 1;
  if (!is_root && *name++ != '/') {
    return NULL;
  }
  return *name && !strchr(name, '/') ? name : NULL;
}

// The names, each with a line's end. Answers how many bytes all of them take; names can be NULL
int fw_vfs_list(const char *folder, char *names, int size) {
  if (!reflashed_file_find(folder)) {
    return -1;
  }
  char *path = canonical(folder);
  size_t path_length = strlen(path);
  int total = 0, written = 0;
  for (File **bucket = files; bucket < files + BUCKETS; bucket++) {
    for (const File *file = *bucket; file; file = file->next) {
      const char *name = name_in(file, path, path_length);
      if (!name) {
        continue;
      }
      int length = (int)strlen(name);
      if (names && written + length + 1 < size) {
        memcpy(names + written, name, length);
        names[written + length] = '\n';
        written += length + 1;
      }
      total += length + 1;
    }
  }
  if (names && written < size) {
    names[written] = 0;
  }
  free(path);
  return total;
}

// Its size; *data is malloc'ed, with a 0 after it
long fw_file_read(const char *path, unsigned char **data) {
  const File *file = reflashed_file_find(path);
  if (!file || file->is_folder) {
    return -1;
  }
  *data = malloc(file->size + 1);
  reflashed_file_read(file, 0, *data, file->size);
  (*data)[file->size] = 0;
  return file->size;
}

int fw_file_write(const char *path, const void *data, long size) {
  make_first_folders();
  File *file = reflashed_file_make(path, 0);
  if (file->is_folder) {
    return -1;
  }
  unsigned char *copy = malloc(size + 1);
  memcpy(copy, data, size);
  reflashed_file_set_data(file, copy, size);
  file->modified = host_date();
  host_vfs_changed(file->path, WRITTEN);
  return 0;
}

// stdio over the file descriptors. Darwin's FILE is opaque to AIR's code: it calls the functions.
#include "file_system.h"

typedef struct {
  int fd;
} FILE;

static FILE standard[] = {{0}, {1}, {2}};
FILE *__stdinp = &standard[0], *__stdoutp = &standard[1], *__stderrp = &standard[2];

static _Bool is_standard(const FILE *stream) {
  return stream->fd <= 2;
}

static int flags_of(const char *mode) {
  _Bool updates = strchr(mode, '+') != NULL;
  int access = updates ? O_RDWR : O_WRONLY;
  switch (mode[0]) {
  case 'r': return updates ? O_RDWR : O_RDONLY;
  case 'w': return access | O_CREAT | O_TRUNC;
  default: return access | O_CREAT | O_APPEND;
  }
}

FILE *fdopen(int fd, const char *mode) {
  (void)mode;
  FILE *stream = calloc(1, sizeof *stream);
  stream->fd = fd;
  return stream;
}

FILE *fopen(const char *path, const char *mode) {
  int fd = open(path, flags_of(mode));
  return fd < 0 ? NULL : fdopen(fd, mode);
}

FILE *_fopen(const char *path, const char *mode) {
  return fopen(path, mode);
}

FILE *freopen(const char *path, const char *mode, FILE *stream) {
  if (stream && !is_standard(stream)) {
    close(stream->fd);
  }
  int fd = open(path, flags_of(mode));
  if (fd < 0) {
    return NULL;
  }
  if (!stream) {
    return fdopen(fd, mode);
  }
  stream->fd = fd;
  return stream;
}

FILE *_freopen(const char *path, const char *mode, FILE *stream) {
  return freopen(path, mode, stream);
}

int fclose(FILE *stream) {
  if (!stream) {
    return -1;
  }
  if (!is_standard(stream)) {
    close(stream->fd);
  }
  _Bool is_ours = stream >= standard && stream < standard + 3;
  if (!is_ours) {
    free(stream);
  }
  return 0;
}

size_t fread(void *to, size_t size, size_t count, FILE *stream) {
  if (!stream || !size) {
    return 0;
  }
  long length = read(stream->fd, to, size * count);
  return length <= 0 ? 0 : (size_t)length / size;
}

size_t fwrite(const void *from, size_t size, size_t count, FILE *stream) {
  if (!stream || !size) {
    return 0;
  }
  long length = write(stream->fd, from, size * count);
  return length < 0 ? 0 : (size_t)length / size;
}

size_t _fwrite(const void *from, size_t size, size_t count, FILE *stream) {
  return fwrite(from, size, count, stream);
}

int fflush(FILE *stream) {
  if (stream && !is_standard(stream)) {
    fsync(stream->fd);
  }
  return 0;
}

int fputc(int character, FILE *stream) {
  unsigned char byte = (unsigned char)character;
  return fwrite(&byte, 1, 1, stream) == 1 ? character : -1;
}

int fputs(const char *text, FILE *stream) {
  return fwrite(text, 1, strlen(text), stream) ? 0 : -1;
}

int _fputs(const char *text, FILE *stream) {
  return fputs(text, stream);
}

int vfprintf(FILE *stream, const char *format, va_list arguments) {
  char text[4096];
  int length = vsnprintf(text, sizeof text, format, arguments);
  fwrite(text, 1, length < (int)sizeof text ? length : (int)sizeof text - 1, stream);
  return length;
}

int fprintf(FILE *stream, const char *format, ...) {
  va_list arguments;
  va_start(arguments, format);
  int length = vfprintf(stream, format, arguments);
  va_end(arguments);
  return length;
}

int setvbuf(FILE *stream, char *buffer, int mode, size_t size) {
  (void)stream;
  (void)buffer;
  (void)mode;
  (void)size;
  return 0;
}

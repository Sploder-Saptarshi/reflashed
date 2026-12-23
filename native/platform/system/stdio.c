// stdio over the file descriptors. Darwin's FILE is opaque to AIR's code: it calls the functions.
#include "file_system.h"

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

int fflush(vfile *f) {
  if (f && f->fd > 2) {
    fsync(f->fd);
  }
  return 0;
}

int fputc(int c, vfile *f) {
  unsigned char ch = (unsigned char)c;
  return fwrite(&ch, 1, 1, f) == 1 ? c : -1;
}

int fputs(const char *s, vfile *f) {
  return fwrite(s, 1, strlen(s), f) ? 0 : -1;
}

int _fputs(const char *s, vfile *f) {
  return fputs(s, f);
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

// What the files of the player's C library share. They stand in for iOS's libSystem and libc++ on wasm32.
// AIR's code was compiled for armv7 iOS: everything here is scalar or uses layouts that are the same on
// wasm32.
#pragma once
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))

IMPORT("host_write") void host_write(int fd, const char *p, int n);
IMPORT("host_now") double host_now(void);  // ms, monotonic
IMPORT("host_date") double host_date(void);  // ms since 1970
IMPORT("host_abort") void host_abort(int code) __attribute__((noreturn));
IMPORT("m_atan2") double m_atan2(double, double);
IMPORT("m_exp") double m_exp(double);
IMPORT("m_pow") double m_pow(double, double);

int *__error(void);  // errno (platform/system/file_descriptors.c)

void *malloc(size_t);
void *realloc(void *, size_t);
void free(void *);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);

size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
int strncasecmp(const char *, const char *, size_t);
char *strchr(const char *, int);
char *strcpy(char *, const char *);
long strtol(const char *, char **, int base);

static inline int lower(int c) {
  return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static inline _Bool is_digit(int c) {
  return c >= '0' && c <= '9';
}

// <stdlib.h>: numbers from text, sorting, random numbers, leaving.
#include "c-library.h"

IMPORT("host_parse_float") double host_parse_float(const char *text);

#define ERANGE 34  // iOS's

// ---- Integers

enum { NO_DIGIT = 99 };

static int digit_value(char c) {
  return is_digit(c) ? c - '0' : lower(c) >= 'a' && lower(c) <= 'z' ? lower(c) - 'a' + 10 : NO_DIGIT;
}

long strtol(const char *text, char **end, int base) {
  while (*text == ' ' || *text == '\t' || *text == '\n') {
    text++;
  }
  _Bool is_negative = *text == '-';
  if (*text == '-' || *text == '+') {
    text++;
  }
  if ((base == 0 || base == 16) && text[0] == '0' && lower(text[1]) == 'x') {
    text += 2;
    base = 16;
  }
  if (base == 0) {
    base = *text == '0' ? 8 : 10;
  }
  long value = 0;
  for (int digit; (digit = digit_value(*text)) < base; text++) {
    value = value * base + digit;
  }
  if (end) {
    *end = (char *)text;
  }
  return is_negative ? -value : value;
}

int atoi(const char *text) {
  return (int)strtol(text, NULL, 10);
}

// ---- Floating point: the longest valid beginning of the text is found here, and the page converts it
// exactly

typedef struct {
  const char *digits;  // after the sign
  const char *end;  // NULL: no number
  _Bool is_hex, is_infinity;
} NumberText;

static const char *skip_digits(const char *text, int base) {
  while (digit_value(*text) < base) {
    text++;
  }
  return text;
}

// "nan" may have something in brackets
static const char *skip_nan(const char *text) {
  text += 3;
  if (*text != '(') {
    return text;
  }
  const char *at = text + 1;
  while (digit_value(*at) != NO_DIGIT || *at == '_') {
    at++;
  }
  return *at == ')' ? at + 1 : text;
}

static const char *skip_exponent(const char *text, char letter) {
  if (lower(*text) != letter) {
    return text;
  }
  const char *digits = text + 1;
  if (*digits == '+' || *digits == '-') {
    digits++;
  }
  return is_digit(*digits) ? skip_digits(digits, 10) : text;
}

static NumberText find_number(const char *text) {
  if (*text == '+' || *text == '-') {
    text++;
  }
  NumberText number = {.digits = text};
  if (!strncasecmp(text, "inf", 3)) {
    number.is_infinity = 1;
    number.end = text + (strncasecmp(text + 3, "inity", 5) ? 3 : 8);
    return number;
  }
  if (!strncasecmp(text, "nan", 3)) {
    number.end = skip_nan(text);
    return number;
  }

  number.is_hex = text[0] == '0' && lower(text[1]) == 'x';
  int base = number.is_hex ? 16 : 10;
  const char *whole = number.is_hex ? text + 2 : text;
  const char *at = skip_digits(whole, base);
  _Bool has_digits = at > whole;
  if (*at == '.') {
    const char *fraction = at + 1;
    at = skip_digits(fraction, base);
    has_digits |= at > fraction;
  }
  if (has_digits) {
    number.end = skip_exponent(at, number.is_hex ? 'p' : 'e');
  } else if (number.is_hex) {  // "0x" alone is a 0
    number.is_hex = 0;
    number.end = text + 1;
  }
  return number;
}

// Exact up to 13 digits; beyond that rounded by the scaling
static double parse_hex(const char *text) {
  _Bool is_negative = *text == '-';
  if (*text == '+' || *text == '-') {
    text++;
  }
  double mantissa = 0;
  int exponent = 0;
  _Bool is_fraction = 0;
  for (text += 2; *text && lower(*text) != 'p'; text++) {
    if (*text == '.') {
      is_fraction = 1;
      continue;
    }
    mantissa = mantissa * 16 + digit_value(*text);
    exponent -= is_fraction ? 4 : 0;
  }
  if (*text) {
    exponent += atoi(text + 1);
  }
  double value = mantissa * m_pow(2, exponent);
  return is_negative ? -value : value;
}

double strtod(const char *text, char **end) {
  const char *start = text;
  while (*start == ' ' || (*start >= '\t' && *start <= '\r')) {
    start++;
  }
  NumberText number = find_number(start);
  if (end) {
    *end = (char *)(number.end ? number.end : text);
  }
  if (!number.end) {
    return 0;
  }

  size_t length = number.end - start;
  char buffer[128], *copy = length < sizeof buffer ? buffer : malloc(length + 1);
  memcpy(copy, start, length);
  copy[length] = 0;
  double value = number.is_hex ? parse_hex(copy) : host_parse_float(copy);
  if (copy != buffer) {
    free(copy);
  }
  if (__builtin_isinf(value) && !number.is_infinity) {
    *__error() = ERANGE;
  }
  return value;
}

// ---- Sorting and searching

typedef int Compare(const void *, const void *);

static void swap(char *a, char *b, size_t size) {
  while (size--) {
    char byte = *a;
    *a++ = *b;
    *b++ = byte;
  }
}

// Shell sort
void qsort(void *base, size_t count, size_t size, Compare *compare) {
  char *items = base;
  for (size_t gap = count / 2; gap > 0; gap /= 2) {
    for (size_t i = gap; i < count; i++) {
      for (size_t j = i; j >= gap; j -= gap) {
        char *item = items + j * size, *before = item - gap * size;
        if (compare(before, item) <= 0) {
          break;
        }
        swap(before, item, size);
      }
    }
  }
}

void *bsearch(const void *key, const void *base, size_t count, size_t size, Compare *compare) {
  size_t low = 0, high = count;
  while (low < high) {
    size_t middle = (low + high) / 2;
    const char *item = (const char *)base + middle * size;
    int order = compare(key, item);
    if (order == 0) {
      return (char *)item;
    }
    if (order < 0) {
      high = middle;
    } else {
      low = middle + 1;
    }
  }
  return NULL;
}

// ---- Random numbers: Darwin's, x = 16807 * x mod (2^31 - 1) (Park and Miller), without overflow (Schrage)

static unsigned long random_state = 1;

void srand(unsigned seed) {
  random_state = seed;
}

int rand(void) {
  long x = (long)(random_state % 0x7ffffffe) + 1;
  x = 16807 * (x % 127773) - 2836 * (x / 127773);
  if (x < 0) {
    x += 0x7fffffff;
  }
  random_state = (unsigned long)x - 1;
  return (int)random_state;
}

// ---- The process

char *getenv(const char *name) {
  (void)name;
  return NULL;
}

void abort(void) {
  host_abort(1);
}

void exit(int code) {
  host_abort(100 + code);
}

// A page never exits
int atexit(void (*handler)(void)) {
  (void)handler;
  return 0;
}

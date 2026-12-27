// printf and scanf. <stdio.h>'s files are platform/system/stdio.c's.
#include "c_library.h"

typedef struct {
  char *at, *end;
  size_t length;  // with what didn't fit
} Output;

static void put(Output *out, char c) {
  if (out->at < out->end) {
    *out->at++ = c;
  }
  out->length++;
}

static void put_times(Output *out, char c, int times) {
  while (times-- > 0) {
    put(out, c);
  }
}

// ---- Numbers. These return where the text ends

static char *write_integer(char *to, unsigned long long value, int base, _Bool is_upper) {
  const char *digits = is_upper ? "0123456789ABCDEF" : "0123456789abcdef";
  char reversed[24];
  int count = 0;
  do {
    reversed[count++] = digits[value % base];
    value /= base;
  } while (value);
  while (count) {
    *to++ = reversed[--count];
  }
  *to = 0;
  return to;
}

// The digits after the point
static char *write_fraction(char *to, double fraction, int precision) {
  for (int i = 0; i < precision; i++) {
    fraction *= 10;
    int digit = (int)fraction;
    *to++ = '0' + digit;
    fraction -= digit;
  }
  *to = 0;
  return to;
}

static void write_exponential(char *to, double value, int precision) {
  int exponent = 0;
  while (value >= 10) {
    value /= 10;
    exponent++;
  }
  while (value < 1 && value != 0) {
    value *= 10;
    exponent--;
  }
  unsigned long long whole = (unsigned long long)value;
  to = write_integer(to, whole, 10, 0);
  *to++ = '.';
  to = write_fraction(to, value - whole, precision);
  *to++ = 'e';
  *to++ = exponent < 0 ? '-' : '+';
  int size = exponent < 0 ? -exponent : exponent;
  if (size < 10) {
    *to++ = '0';
  }
  write_integer(to, size, 10, 0);
}

static void drop_last_zeros(char *text, char *end) {
  while (end > text && end[-1] == '0') {
    *--end = 0;
  }
  if (end > text && end[-1] == '.') {
    *--end = 0;
  }
}

// %f, %g and %e as far as diagnostics need them
static void write_double(char *to, double value, int precision, char conversion) {
  char *text = to;
  if (value != value) {
    strcpy(to, "nan");
    return;
  }
  if (value < 0) {
    *to++ = '-';
    value = -value;
  }
  if (value == __builtin_inf()) {
    strcpy(to, "inf");
    return;
  }
  if (precision < 0) {
    precision = 6;
  }
  _Bool is_shortest = conversion == 'g';
  if (conversion == 'e' || (is_shortest && (value >= 1e16 || (value < 1e-4 && value != 0)))) {
    write_exponential(to, value, precision);
    return;
  }

  double half = 0.5;
  for (int i = 0; i < precision; i++) {
    half /= 10;
  }
  value += half;
  unsigned long long whole = (unsigned long long)value;
  to = write_integer(to, whole, 10, 0);
  if (precision) {
    *to++ = '.';
    to = write_fraction(to, value - (double)whole, precision);
    if (is_shortest) {
      drop_last_zeros(text, to);
    }
  }
}

// ---- Arguments. The callers are armv7 code, which passes variadic doubles and long longs on 4-byte slots
// (native/retarget/passes/FreezeLayout.cpp); clang's va_arg for wasm32 would skip to an 8-byte boundary

static unsigned long long next_long_long(va_list *arguments) {
  unsigned long long value;
  char *at = *(char **)arguments;
  memcpy(&value, at, sizeof value);
  *(char **)arguments = at + sizeof value;
  return value;
}

static double next_double(va_list *arguments) {
  union {
    unsigned long long bits;
    double number;
  } value = {next_long_long(arguments)};

  return value.number;
}

// ---- Conversion specifications: %[flags][width][.precision][length]conversion

typedef struct {
  _Bool is_left, has_zeros, has_plus, has_space;
  int width, precision;  // precision -1: none given
  _Bool is_long_long;
  char conversion;
} Specification;

static int parse_count(const char **format, va_list *arguments) {
  if (**format == '*') {
    (*format)++;
    return va_arg(*arguments, int);
  }
  int count = 0;
  while (is_digit(**format)) {
    count = count * 10 + *(*format)++ - '0';
  }
  return count;
}

// Leaves the format at the conversion's letter
static Specification parse_specification(const char **format, va_list *arguments) {
  Specification spec = {.precision = -1};
  for (;; (*format)++) {
    char flag = **format;
    if (flag == '-') {
      spec.is_left = 1;
    } else if (flag == '0') {
      spec.has_zeros = 1;
    } else if (flag == '+') {
      spec.has_plus = 1;
    } else if (flag == ' ') {
      spec.has_space = 1;
    } else if (flag != '#') {
      break;
    }
  }
  spec.width = parse_count(format, arguments);
  if (**format == '.') {
    (*format)++;
    spec.precision = parse_count(format, arguments);
  }
  int longs = 0;
  for (; **format && strchr("lhzjtq", **format); (*format)++) {
    longs += **format == 'l' || **format == 'q';
  }
  spec.is_long_long = longs >= 2;
  spec.conversion = **format;
  return spec;
}

static void put_converted(Output *out, const Specification *spec, va_list *arguments) {
  char buffer[352] = "";
  const char *text = buffer;
  char conversion = spec->conversion, sign = 0;
  int max_length = -1;
  switch (conversion) {
  case 'd':
  case 'i': {
    long long value = spec->is_long_long ? (long long)next_long_long(arguments) : va_arg(*arguments, int);
    sign = value < 0 ? '-' : spec->has_plus ? '+' : spec->has_space ? ' ' : 0;
    write_integer(buffer, value < 0 ? -(unsigned long long)value : (unsigned long long)value, 10, 0);
    break;
  }
  case 'u':
  case 'x':
  case 'X':
  case 'o': {
    unsigned long long value = spec->is_long_long ? next_long_long(arguments) : va_arg(*arguments, unsigned);
    int base = conversion == 'o' ? 8 : conversion == 'u' ? 10 : 16;
    write_integer(buffer, value, base, conversion == 'X');
    break;
  }
  case 'p':
    strcpy(buffer, "0x");
    write_integer(buffer + 2, (uintptr_t)va_arg(*arguments, void *), 16, 0);
    break;
  case 'c': buffer[0] = (char)va_arg(*arguments, int); break;
  case 's':
    text = va_arg(*arguments, const char *);
    if (!text) {
      text = "(null)";
    }
    max_length = spec->precision;
    break;
  case 'f':
  case 'F':
  case 'g':
  case 'G':
  case 'e':
  case 'E': write_double(buffer, next_double(arguments), spec->precision, lower(conversion)); break;
  case '%': buffer[0] = '%'; break;
  default:
    buffer[0] = '%';
    buffer[1] = conversion;
    break;
  }

  int length = (int)strlen(text);
  if (max_length >= 0 && max_length < length) {
    length = max_length;
  }
  int padding = spec->width - length - (sign != 0);
  if (!spec->is_left && !spec->has_zeros) {
    put_times(out, ' ', padding);
  }
  if (sign) {
    put(out, sign);
  }
  if (!spec->is_left && spec->has_zeros) {
    put_times(out, '0', padding);
  }
  for (int i = 0; i < length; i++) {
    put(out, text[i]);
  }
  if (spec->is_left) {
    put_times(out, ' ', padding);
  }
}

// ---- printf and its variants

int vsnprintf(char *to, size_t size, const char *format, va_list arguments) {
  Output out = {to, size ? to + size - 1 : to, 0};
  for (; *format; format++) {
    if (*format != '%') {
      put(&out, *format);
      continue;
    }
    format++;
    Specification spec = parse_specification(&format, &arguments);
    put_converted(&out, &spec, &arguments);
    if (!spec.conversion) {
      break;
    }
  }
  if (size) {
    *out.at = 0;
  }
  return (int)out.length;
}

int snprintf(char *to, size_t size, const char *format, ...) {
  va_list arguments;
  va_start(arguments, format);
  int length = vsnprintf(to, size, format, arguments);
  va_end(arguments);
  return length;
}

int sprintf(char *to, const char *format, ...) {
  va_list arguments;
  va_start(arguments, format);
  int length = vsnprintf(to, 1 << 20, format, arguments);
  va_end(arguments);
  return length;
}

int printf(const char *format, ...) {
  char line[2048];
  va_list arguments;
  va_start(arguments, format);
  int length = vsnprintf(line, sizeof line, format, arguments);
  va_end(arguments);
  host_write(1, line, (int)strlen(line));
  return length;
}

// ---- scanf: AIR reads integers only

int sscanf(const char *text, const char *format, ...) {
  va_list arguments;
  va_start(arguments, format);
  int count = 0;
  for (; *format; format++) {
    if (*format != '%') {
      if (*text++ != *format) {
        break;
      }
      continue;
    }
    format++;
    while (*format == 'l' || *format == 'h') {
      format++;
    }
    if (!*format || !strchr("diux", *format)) {
      break;
    }
    char *end;
    long value = strtol(text, &end, *format == 'x' ? 16 : 10);
    if (end == text) {
      break;
    }
    *va_arg(arguments, int *) = (int)value;
    text = end;
    count++;
  }
  va_end(arguments);
  return count;
}

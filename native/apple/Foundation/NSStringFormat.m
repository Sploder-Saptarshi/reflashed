// Formatting: the conversions of printf, %@ (description) and %C and %S (unichar).
#include "NSString.h"

// How many bytes follow this first one, -1 if it can't be a first one
static int continuation_bytes(unsigned char first) {
  return first < 0x80 ? 0 : first < 0xc2 ? -1 : first < 0xe0 ? 1 : first < 0xf0 ? 2 : first < 0xf5 ? 3 : -1;
}

static _Bool is_utf8(const unsigned char *text) {
  while (*text) {
    int left = continuation_bytes(*text++);
    if (left < 0) {
      return 0;
    }
    while (left--) {
      if ((*text++ & 0xc0) != 0x80) {
        return 0;
      }
    }
  }
  return 1;
}

// %s: UTF-8, or the system code page's bytes (SWF 5 text)
void fw_append_utf8(NSStringImpl *output, const char *text) {
  id string = [[NSStringImpl alloc]
      initWithBytes:text
             length:strlen(text)
           encoding:is_utf8((const unsigned char *)text) ? NSUTF8StringEncoding
                                                         : NSWindowsCP1252StringEncoding];
  [output appendString:string];
  [string release];
}

void fw_append_utf16(NSStringImpl *output, const unichar *text, NSUInteger length) {
  id string = [[NSStringImpl alloc] initWithCharacters:text length:length];
  [output appendString:string];
  [string release];
}

// ---- Conversion specifications: %[flags][width][.precision][length]conversion

typedef struct {
  const unichar *at, *end;
} Reader;

typedef struct {
  char text[64];  // for snprintf: with numbers in place of the asterisks and without the length
  int length;
  _Bool is_long_long;
  unichar conversion;  // 0: the format ended before it
} Specification;

enum { MAX_COPIED = 24 };  // leaves room for a number, the length and the conversion

static void add(Specification *spec, char c) {
  spec->text[spec->length++] = c;
  spec->text[spec->length] = 0;
}

static _Bool is_next_in(const Reader *reader, const char *set) {
  unichar next = reader->at < reader->end ? *reader->at : 0;
  return next && next < 0x80 && strchr(set, next);
}

static void copy_while_in(Specification *spec, Reader *reader, const char *set) {
  while (is_next_in(reader, set) && spec->length < MAX_COPIED) {
    add(spec, (char)*reader->at++);
  }
}

static void copy_count(Specification *spec, Reader *reader, va_list *arguments) {
  if (is_next_in(reader, "*")) {
    reader->at++;
    spec->length += snprintf(spec->text + spec->length, 12, "%d", va_arg(*arguments, int));
  }
  copy_while_in(spec, reader, "0123456789");
}

// Reads from the percent sign to the conversion's letter
static Specification read_specification(Reader *reader, va_list *arguments) {
  Specification spec = {0};
  add(&spec, (char)*reader->at++);
  copy_while_in(&spec, reader, "-+ #0'");
  copy_count(&spec, reader, arguments);
  if (is_next_in(reader, ".")) {
    add(&spec, (char)*reader->at++);
    copy_count(&spec, reader, arguments);
  }
  int longs = 0;
  for (; is_next_in(reader, "lhqztjL"); reader->at++) {
    longs += *reader->at == 'l' ? 1 : *reader->at == 'q' || *reader->at == 'j' ? 2 : 0;
  }
  spec.is_long_long = longs >= 2;
  spec.conversion = reader->at < reader->end ? *reader->at++ : 0;
  return spec;
}

// ---- Conversions

static void append_text(NSStringImpl *output, const Specification *spec, const char *text) {
  int length = snprintf(NULL, 0, spec->text, text);
  char *padded = malloc(length + 1);
  snprintf(padded, length + 1, spec->text, text);
  fw_append_utf8(output, padded);
  free(padded);
}

static NSUInteger length_of(const unichar *text) {
  NSUInteger length = 0;
  while (text && text[length]) {
    length++;
  }
  return length;
}

static void append_converted(NSStringImpl *output, Specification *spec, va_list *arguments, Reader source) {
  _Bool is_plain = spec->length == 1;
  char number[512];
  switch (spec->conversion) {
  case '@': {
    id object = va_arg(*arguments, id);
    fw_append_utf8(output, object ? fw_utf8([object description]) : "(null)");
    break;
  }
  case '%': fw_append_utf8(output, "%"); break;
  case 'd':
  case 'i':
  case 'u':
  case 'x':
  case 'X':
  case 'o':
  case 'c':
    if (spec->is_long_long) {
      add(spec, 'l');
      add(spec, 'l');
      add(spec, (char)spec->conversion);
      snprintf(number, sizeof number, spec->text, va_arg(*arguments, long long));
    } else {
      add(spec, (char)spec->conversion);
      snprintf(number, sizeof number, spec->text, va_arg(*arguments, int));
    }
    fw_append_utf8(output, number);
    break;
  case 'f':
  case 'F':
  case 'e':
  case 'E':
  case 'g':
  case 'G':
  case 'a':
  case 'A':
    add(spec, (char)spec->conversion);
    snprintf(number, sizeof number, spec->text, va_arg(*arguments, double));
    fw_append_utf8(output, number);
    break;
  case 's': {
    const char *text = va_arg(*arguments, const char *);
    if (!text) {
      text = "(null)";
    }
    if (is_plain) {
      fw_append_utf8(output, text);
    } else {
      add(spec, 's');
      append_text(output, spec, text);
    }
    break;
  }
  case 'p':
    snprintf(number, sizeof number, "%p", va_arg(*arguments, void *));
    fw_append_utf8(output, number);
    break;
  case 'C': {
    unichar character = (unichar)va_arg(*arguments, int);
    fw_append_utf16(output, &character, 1);
    break;
  }
  case 'S': {
    const unichar *text = va_arg(*arguments, const unichar *);
    fw_append_utf16(output, text, length_of(text));
    break;
  }
  default: fw_append_utf16(output, source.at, source.end - source.at); break;
  }
}

@implementation NSStringImpl (Format)

- (id)initWithFormat:(id)format arguments:(va_list)arguments {
  unichar buffer[256];
  const unichar *text = fw_strchars(format, buffer, 256);
  Reader reader = {text, text + fw_strlen(format)};
  while (reader.at < reader.end) {
    const unichar *start = reader.at;
    if (*start != '%') {
      while (reader.at < reader.end && *reader.at != '%') {
        reader.at++;
      }
      fw_append_utf16(self, start, reader.at - start);
      continue;
    }
    Specification spec = read_specification(&reader, &arguments);
    if (spec.conversion) {
      append_converted(self, &spec, &arguments, (Reader){start, reader.at});
    }
  }
  return self;
}

@end

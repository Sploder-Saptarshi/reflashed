// Reads and writes property lists as XML
#include "PropertyList.h"

@interface NSDictionary (Keys)
- (id)allKeys;
@end

/* --- base64 --- */

static int base64Value(int c) {
  return c >= 'A' && c <= 'Z'   ? c - 'A'
         : c >= 'a' && c <= 'z' ? c - 'a' + 26
         : c >= '0' && c <= '9' ? c - '0' + 52
         : c == '+'             ? 62
         : c == '/'             ? 63
                                : -1;
}

// Skips what is not base64: the text is broken into lines
static id decodeBase64(id string) {
  const char *text = [string UTF8String];
  unsigned char *bytes = malloc(strlen(text) * 3 / 4 + 4);
  size_t length = 0;
  unsigned pending = 0;
  int bits = 0;
  for (; *text; text++) {
    int value = base64Value(*text);
    if (value < 0) {
      continue;
    }
    pending = pending << 6 | value;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      bytes[length++] = pending >> bits & 255;
    }
  }
  return [NSData dataWithBytesNoCopy:bytes length:length freeWhenDone:YES];
}

static void appendBase64(id out, id data) {
  static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const unsigned char *p = [data bytes];
  NSUInteger length = [data length];
  for (NSUInteger i = 0; i < length; i += 3) {
    BOOL second = i + 1 < length, third = i + 2 < length;
    unsigned group = p[i] << 16 | (second ? p[i + 1] << 8 : 0) | (third ? p[i + 2] : 0);
    char four[] = {
        digits[group >> 18],
        digits[group >> 12 & 63],
        second ? digits[group >> 6 & 63] : '=',
        third ? digits[group & 63] : '=',
        0,
    };
    [out appendString:fw_str(four)];
  }
}

/* --- reading --- */

typedef struct {
  const char *p, *end;
} Reader;

typedef struct {
  char name[32];
  BOOL closing;  // </name>
  BOOL empty;  // <name/>
} Tag;

static void skipSpace(Reader *r) {
  while (r->p < r->end && (*r->p == ' ' || *r->p == '\t' || *r->p == '\n' || *r->p == '\r')) {
    r->p++;
  }
}

static void skipPast(Reader *r, const char *text) {
  size_t length = strlen(text);
  while (r->p + length <= r->end && memcmp(r->p, text, length)) {
    r->p++;
  }
  r->p += length;
}

// Space, <?xml ...?>, <!DOCTYPE ...> and comments
static void skipToTag(Reader *r) {
  for (;;) {
    skipSpace(r);
    if (r->p + 1 >= r->end || r->p[0] != '<' || (r->p[1] != '?' && r->p[1] != '!')) {
      return;
    }
    if (r->p + 3 < r->end && r->p[2] == '-' && r->p[3] == '-') {
      r->p += 4;
      skipPast(r, "-->");
    } else {
      skipPast(r, ">");
    }
  }
}

static BOOL readTag(Reader *r, Tag *tag) {
  skipToTag(r);
  if (r->p >= r->end || *r->p != '<') {
    return NO;
  }
  r->p++;
  tag->empty = NO;
  tag->closing = *r->p == '/';
  if (tag->closing) {
    r->p++;
  }
  size_t length = 0;
  while (r->p < r->end && *r->p != '>' && *r->p != ' ' && *r->p != '/' && length < sizeof tag->name - 1) {
    tag->name[length++] = *r->p++;
  }
  tag->name[length] = 0;
  while (r->p < r->end && *r->p != '>') {
    if (*r->p++ == '/') {
      tag->empty = YES;
    }
  }
  r->p++;
  return YES;
}

static char *appendUtf8(char *out, unsigned c) {
  if (c < 0x80) {
    *out++ = (char)c;
  } else if (c < 0x800) {
    *out++ = 0xc0 | c >> 6;
    *out++ = 0x80 | (c & 63);
  } else {
    *out++ = 0xe0 | c >> 12;
    *out++ = 0x80 | (c >> 6 & 63);
    *out++ = 0x80 | (c & 63);
  }
  return out;
}

// &#65; or &#x41; at `p`: writes the character and returns where the text goes on
static const char *decodeCharacterReference(const char *p, const char *end, char **out) {
  p += 2;
  BOOL hex = *p == 'x';
  if (hex) {
    p++;
  }
  unsigned c = 0;
  for (; p < end && *p != ';'; p++) {
    c = hex ? c * 16 + (*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10) : c * 10 + (*p - '0');
  }
  *out = appendUtf8(*out, c);
  return p < end ? p + 1 : end;
}

// An entity at `p`: writes its character and returns where the text goes on, or NULL if it is none
static const char *decodeEntity(const char *p, const char *end, char **out) {
  static const struct {
    const char *text;
    char character;
  } entities[] = {{"&lt;", '<'}, {"&gt;", '>'}, {"&amp;", '&'}, {"&quot;", '"'}, {"&apos;", '\''}};

  for (size_t i = 0; i < sizeof entities / sizeof *entities; i++) {
    size_t length = strlen(entities[i].text);
    if (!strncmp(p, entities[i].text, length)) {
      *(*out)++ = entities[i].character;
      return p + length;
    }
  }
  return p[1] == '#' ? decodeCharacterReference(p, end, out) : NULL;
}

// What is there up to the next tag
static id readText(Reader *r) {
  const char *start = r->p;
  while (r->p < r->end && *r->p != '<') {
    r->p++;
  }
  char *text = malloc(r->p - start + 1), *out = text;
  for (const char *p = start; p < r->p;) {
    const char *after = *p == '&' ? decodeEntity(p, r->p, &out) : NULL;
    if (after) {
      p = after;
    } else {
      *out++ = *p++;
    }
  }
  *out = 0;
  id string = fw_str(text);
  free(text);
  return string;
}

static id readValue(Reader *r, const Tag *tag);

static id readDictionary(Reader *r) {
  id dictionary = [NSMutableDictionary dictionary];
  Tag tag, closing;
  while (readTag(r, &tag) && !tag.closing) {
    id key = @"";
    if (!tag.empty) {
      key = readText(r);
      readTag(r, &closing);
    }
    if (!readTag(r, &tag)) {
      break;
    }
    id value = readValue(r, &tag);
    if (value) {
      [dictionary setObject:value forKey:key];
    }
  }
  return dictionary;
}

static id readArray(Reader *r) {
  id array = [NSMutableArray array];
  Tag tag;
  while (readTag(r, &tag) && !tag.closing) {
    id value = readValue(r, &tag);
    if (value) {
      [array addObject:value];
    }
  }
  return array;
}

// The value whose first tag has been read
static id readValue(Reader *r, const Tag *tag) {
  const char *type = tag->name;
  if (!strcmp(type, "dict")) {
    return tag->empty ? [NSMutableDictionary dictionary] : readDictionary(r);
  }
  if (!strcmp(type, "array")) {
    return tag->empty ? [NSMutableArray array] : readArray(r);
  }
  if (!strcmp(type, "true") || !strcmp(type, "false")) {
    return [NSNumber numberWithBool:type[0] == 't'];
  }

  id text = @"";
  if (!tag->empty) {
    Tag closing;
    text = readText(r);
    readTag(r, &closing);
  }
  if (!strcmp(type, "integer")) {
    return [NSNumber numberWithLongLong:[text longLongValue]];
  }
  if (!strcmp(type, "real")) {
    return [NSNumber numberWithDouble:[text doubleValue]];
  }
  if (!strcmp(type, "data")) {
    return decodeBase64(text);
  }
  if (!strcmp(type, "date")) {
    return [NSDate dateWithTimeIntervalSinceReferenceDate:0];
  }
  return text;
}

id fw_plist_read_xml(const char *text, size_t length) {
  Reader reader = {text, text + length};
  Tag tag;
  if (!readTag(&reader, &tag) || (!strcmp(tag.name, "plist") && !readTag(&reader, &tag))) {
    return nil;
  }
  return readValue(&reader, &tag);
}

/* --- writing --- */

static void appendEscaped(id out, id string) {
  string = [string stringByReplacingOccurrencesOfString:@"&" withString:@"&amp;"];
  string = [string stringByReplacingOccurrencesOfString:@"<" withString:@"&lt;"];
  string = [string stringByReplacingOccurrencesOfString:@">" withString:@"&gt;"];
  [out appendString:string];
}

static void appendNumber(id out, id number) {
  switch ([number objCType][0]) {
  case 'c': [out appendString:[number boolValue] ? @"<true/>" : @"<false/>"]; break;
  case 'd': [out appendFormat:@"<real>%@</real>", [number description]]; break;
  default: [out appendFormat:@"<integer>%lld</integer>", [number longLongValue]];
  }
}

static BOOL isA(id value, const char *className) {
  return [value isKindOfClass:objc_lookUpClass(className)];
}

static void appendValue(id out, id value) {
  if (isA(value, "NSString")) {
    [out appendString:@"<string>"];
    appendEscaped(out, value);
    [out appendString:@"</string>"];
  } else if (isA(value, "NSNumber")) {
    appendNumber(out, value);
  } else if (isA(value, "NSDictionary")) {
    [out appendString:@"<dict>"];
    for (id key in [value allKeys]) {
      [out appendString:@"<key>"];
      appendEscaped(out, key);
      [out appendString:@"</key>"];
      appendValue(out, [value objectForKey:key]);
    }
    [out appendString:@"</dict>"];
  } else if (isA(value, "NSArray")) {
    [out appendString:@"<array>"];
    for (id element in value) {
      appendValue(out, element);
    }
    [out appendString:@"</array>"];
  } else if (isA(value, "NSData")) {
    [out appendString:@"<data>"];
    appendBase64(out, value);
    [out appendString:@"</data>"];
  } else if (isA(value, "NSDate")) {
    [out appendFormat:@"<real>%f</real>", [value timeIntervalSinceReferenceDate]];
  }
}

id fw_plist_xml(id value) {
  id out = [NSMutableString
      stringWithString:@"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">"];
  appendValue(out, value);
  [out appendString:@"</plist>\n"];
  return out;
}

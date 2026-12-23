// Reads binary property lists ("bplist00"): objects, a table of their offsets, and 32 bytes that describe the
// table. Objects name each other by their index in the table. Everything is big-endian.
#include "PropertyList.h"

enum { TRAILER_SIZE = 32, MAX_DEPTH = 64 };

typedef struct {
  const unsigned char *bytes;
  size_t length;
  int offsetSize, referenceSize;
  uint64_t objects, top, offsetTable;
} BinaryList;

static uint64_t readInteger(const unsigned char *p, int size) {
  uint64_t value = 0;
  while (size--) {
    value = value << 8 | *p++;
  }
  return value;
}

static double readDouble(const unsigned char *p) {
  uint64_t bits = readInteger(p, 8);
  double value;
  memcpy(&value, &bits, 8);
  return value;
}

static float readFloat(const unsigned char *p) {
  uint32_t bits = (uint32_t)readInteger(p, 4);
  float value;
  memcpy(&value, &bits, 4);
  return value;
}

// The marker's low four bits, or an integer object after it if they are 15
static uint64_t readLength(const unsigned char **p, int low) {
  if (low != 15) {
    return low;
  }
  int size = 1 << (*(*p)++ & 15);
  uint64_t length = readInteger(*p, size);
  *p += size;
  return length;
}

static id readUtf16(const unsigned char *p, uint64_t length) {
  unichar *characters = malloc(length * 2 + 2);
  for (uint64_t i = 0; i < length; i++) {
    characters[i] = (unichar)readInteger(p + 2 * i, 2);
  }
  id string = fw_strn(characters, length);
  free(characters);
  return string;
}

static id readObject(const BinaryList *list, uint64_t index, int depth);

// The object that the i-th reference at p names
static id readReferenced(const BinaryList *list, const unsigned char *p, uint64_t i, int depth) {
  return readObject(list, readInteger(p + i * list->referenceSize, list->referenceSize), depth + 1);
}

static id readArray(const BinaryList *list, const unsigned char *p, uint64_t length, int depth) {
  id array = [NSMutableArray array];
  for (uint64_t i = 0; i < length; i++) {
    id value = readReferenced(list, p, i, depth);
    if (value) {
      [array addObject:value];
    }
  }
  return array;
}

// All the keys, then all the values
static id readDictionary(const BinaryList *list, const unsigned char *p, uint64_t length, int depth) {
  id dictionary = [NSMutableDictionary dictionary];
  for (uint64_t i = 0; i < length; i++) {
    id key = readReferenced(list, p, i, depth);
    id value = readReferenced(list, p, length + i, depth);
    if (key && value) {
      [dictionary setObject:value forKey:key];
    }
  }
  return dictionary;
}

static id readObject(const BinaryList *list, uint64_t index, int depth) {
  if (index >= list->objects || depth > MAX_DEPTH) {
    return nil;
  }
  uint64_t offset = readInteger(list->bytes + list->offsetTable + index * list->offsetSize, list->offsetSize);
  if (offset >= list->length) {
    return nil;
  }
  const unsigned char *p = list->bytes + offset;
  int marker = *p++, low = marker & 15;
  uint64_t length;
  switch (marker >> 4) {
  case 0x0: return low == 8 || low == 9 ? [NSNumber numberWithBool:low == 9] : nil;
  case 0x1: return [NSNumber numberWithLongLong:(long long)readInteger(p, 1 << low)];
  case 0x2: return [NSNumber numberWithDouble:low == 2 ? readFloat(p) : readDouble(p)];
  case 0x3: return [NSDate dateWithTimeIntervalSinceReferenceDate:readDouble(p)];
  case 0x4: length = readLength(&p, low); return [NSData dataWithBytes:p length:length];
  case 0x5:
    length = readLength(&p, low);
    return [[[NSString alloc] initWithBytes:p length:length encoding:1] autorelease];
  case 0x6: length = readLength(&p, low); return readUtf16(p, length);
  case 0xa: length = readLength(&p, low); return readArray(list, p, length, depth);
  case 0xd: length = readLength(&p, low); return readDictionary(list, p, length, depth);
  default: return nil;
  }
}

BOOL fw_plist_is_binary(const void *bytes, size_t length) {
  return length >= 8 && !memcmp(bytes, "bplist00", 8);
}

id fw_plist_read_binary(const unsigned char *bytes, size_t length) {
  if (length < 8 + TRAILER_SIZE) {
    return nil;
  }
  const unsigned char *trailer = bytes + length - TRAILER_SIZE;
  BinaryList list = {
      .bytes = bytes,
      .length = length,
      .offsetSize = trailer[6],
      .referenceSize = trailer[7],
      .objects = readInteger(trailer + 8, 8),
      .top = readInteger(trailer + 16, 8),
      .offsetTable = readInteger(trailer + 24, 8),
  };
  if (list.offsetTable + list.objects * list.offsetSize > length) {
    return nil;
  }
  return readObject(&list, list.top, 0);
}

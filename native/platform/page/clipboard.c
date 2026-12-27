// The clipboard of text fields and System.setClipboard (stubs in AIR for iOS): the page's, through
// src/player/host/page/system.ts. Text is UTF-8 from SWF 6 on and Latin-1 before.
#include <stddef.h>
#include "../../air_names.h"

enum { MAX_TEXT = 1 << 20, FIRST_UNICODE_VERSION = 6 };

int host_clipboard_get(char *utf8, int size);  // its length, which may be larger
void host_clipboard_set(const char *utf8);
void *SystemNew(size_t size, int options);
void *malloc(size_t);
void free(void *);
char *strcpy(char *, const char *);
size_t strlen(const char *);

static _Bool continues_character(char byte) {
  return (byte & 0xc0) == 0x80;
}

// In place: it gets no longer
static void utf8_to_latin1(char *text) {
  char *to = text;
  for (const char *from = text; *from;) {
    unsigned char first = (unsigned char)*from++;
    if (first < 0x80) {
      *to++ = (char)first;
      continue;
    }
    _Bool is_latin1 = (first & 0xfc) == 0xc0;
    *to++ = is_latin1 ? (char)(first << 6 | (*from & 0x3f)) : '?';
    while (continues_character(*from)) {
      from++;
    }
  }
  *to = 0;
}

// utf8 has room for twice the text
static void latin1_to_utf8(const char *text, char *utf8) {
  for (; *text; text++) {
    unsigned char character = (unsigned char)*text;
    if (character < 0x80) {
      *utf8++ = (char)character;
    } else {
      *utf8++ = (char)(0xc0 | character >> 6);
      *utf8++ = (char)(0x80 | (character & 0x3f));
    }
  }
  *utf8 = 0;
}

static void end_at_character(char *utf8, int length) {
  while (length && continues_character(utf8[length])) {
    length--;
  }
  utf8[length] = 0;
}

// The caller frees it with MMgc::SystemDelete
char *PlatformEClipboard_GetClipboard(void *self, int version) {
  (void)self;
  char *text = malloc(MAX_TEXT), *result = NULL;
  int length = text ? host_clipboard_get(text, MAX_TEXT) : 0;
  if (length > 0) {
    end_at_character(text, length < MAX_TEXT ? length : MAX_TEXT - 1);
    if (version < FIRST_UNICODE_VERSION) {
      utf8_to_latin1(text);
    }
    result = SystemNew(strlen(text) + 1, 0);
    if (result) {
      strcpy(result, text);
    }
  }
  free(text);
  return result;
}

void PlatformEClipboard_SetClipboard(const char *text, int version) {
  if (!text) {
    return;
  }
  if (version >= FIRST_UNICODE_VERSION) {
    host_clipboard_set(text);
    return;
  }
  char *utf8 = malloc(strlen(text) * 2 + 1);
  if (utf8) {
    latin1_to_utf8(text, utf8);
    host_clipboard_set(utf8);
    free(utf8);
  }
}

void PlatformEClipboard_SetRichTextClipboard(void *self, const char *rich, const char *text) {
  (void)self;
  (void)rich;
  if (text) {
    host_clipboard_set(text);
  }
}

_Bool PlatformEClipboard_CanPaste(void) {
  char first;
  return host_clipboard_get(&first, 1) > 0;
}

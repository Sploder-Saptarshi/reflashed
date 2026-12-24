// Mouse.registerCursor: the movie's own cursors, which AIR for iOS drops (supportsNativeCursor is false, and
// setting Mouse.cursor to a registered name throws #2008). While one is in use the player believes in the
// arrow, and the page shows the bitmap. native/retarget/ir-patches.txt renames AIR's three definitions that
// stay in use.
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"
#include "../fields.h"
#include "../utf8_string.h"
#include "cursor.h"

typedef struct {
  double x, y;
} Point;

// AIRRuntime, CorePlayer
#define RUNTIME_PLAYER 52
#define PLAYER_AVM_CORE 60
// MouseDesktop, PlayerToplevel
#define MOUSE_TOPLEVEL 8
#define TOPLEVEL_CLASSES 36
// MouseCursorDataObject
#define CURSOR_HOT_SPOT 16
#define CURSOR_FRAME_RATE 32
#define CURSOR_BITMAPS 40  // Vector.<BitmapData>
#define VECTOR_LIST 24
#define VECTOR_LENGTH 28
#define LIST_ITEMS 8

enum { MAX_CURSORS = 256, MAX_SIZE = 32, ARGUMENT_ERROR_CLASS = 28 };

// Errors
enum { INVALID_SIZE = 2004, INVALID_VALUE = 2008 };

void *malloc(size_t);
void free(void *);
int strcmp(const char *, const char *);
char *strdup(const char *);
void host_cursor_image(int cursor, int frame, int frames, int width, int height, const uint32_t *argb,
                       int hot_x, int hot_y, double frame_rate);

void *AvmCore_newStringUTF8(void *core, const char *text, int length, _Bool strict);
void *AvmCore_toErrorString(void *core, const char *text);
void *ClassManifestBase_lazyInitClass(void *classes, unsigned id);
void ClassClosure_throwError(void *class, int id, void *first, void *second, void *third);
void PlayerToplevel_checkNull(void *toplevel, void *value, const char *name);
unsigned BitmapDataObject_getPixel32(void *bitmap, int x, int y);
int BitmapDataObject_get_width(void *bitmap);
int BitmapDataObject_get_height(void *bitmap);
void *runtime_AIRRuntime_getRuntime(void);
void air_orig_SetCursorImpl(void *mouse, void *name);
void *air_orig_get_cursor(void *class);

static char *names[MAX_CURSORS];  // NULL: free
static int in_use = -1;

static int find(const char *name) {
  for (int i = 0; name && i < MAX_CURSORS; i++) {
    if (names[i] && !strcmp(names[i], name)) {
      return i;
    }
  }
  return -1;
}

static int add(const char *name) {
  for (int i = 0; name && i < MAX_CURSORS; i++) {
    if (!names[i]) {
      names[i] = strdup(name);
      return i;
    }
  }
  return -1;
}

// The number of the cursor with an ActionScript string's name, or -1
static int look_up(void *name, _Bool adds) {
  StUTF8String utf8;
  StUTF8String_construct(&utf8, name);
  int cursor = find(utf8.text);
  if (cursor < 0 && adds) {
    cursor = add(utf8.text);
  }
  StUTF8String_destroy(&utf8);
  return cursor;
}

static void *avm_core(void) {
  return FIELD(FIELD(runtime_AIRRuntime_getRuntime(), RUNTIME_PLAYER, void *), PLAYER_AVM_CORE, void *);
}

static void *new_string(const char *text) {
  return AvmCore_newStringUTF8(avm_core(), text, -1, 0);
}

static void throw_argument_error(void *mouse, int id, const char *parameter) {
  void *classes = FIELD(FIELD(mouse, MOUSE_TOPLEVEL, void *), TOPLEVEL_CLASSES, void *);
  ClassClosure_throwError(ClassManifestBase_lazyInitClass(classes, ARGUMENT_ERROR_CLASS), id,
                          AvmCore_toErrorString(avm_core(), parameter), NULL, NULL);
}

static void *bitmap_at(void *bitmaps, int index) {
  uintptr_t atom = FIELD(FIELD(bitmaps, VECTOR_LIST, void *), LIST_ITEMS + index * 4, uintptr_t);
  return (void *)(atom & ~(uintptr_t)7);
}

static _Bool fits(int size) {
  return size >= 1 && size <= MAX_SIZE;
}

static _Bool is_cursor_bitmap(void *bitmap) {
  return bitmap && fits(BitmapDataObject_get_width(bitmap)) && fits(BitmapDataObject_get_height(bitmap));
}

// The checks of Flash Player's MouseDesktop::RegisterCursorImpl, in its order
static _Bool check(void *mouse, void *name, void *data) {
  void *toplevel = FIELD(mouse, MOUSE_TOPLEVEL, void *);
  PlayerToplevel_checkNull(toplevel, data, "cursorData");
  PlayerToplevel_checkNull(toplevel, name, "name");
  void *bitmaps = FIELD(data, CURSOR_BITMAPS, void *);
  if (!bitmaps) {
    return 0;
  }
  int count = FIELD(bitmaps, VECTOR_LENGTH, int);
  if (!count) {
    throw_argument_error(mouse, INVALID_VALUE, "cursorData");
    return 0;
  }
  Point hot_spot = FIELD(data, CURSOR_HOT_SPOT, Point);
  if (hot_spot.x < 0 || hot_spot.x > MAX_SIZE - 1 || hot_spot.y < 0 || hot_spot.y > MAX_SIZE - 1) {
    throw_argument_error(mouse, INVALID_VALUE, "hotSpot");
    return 0;
  }
  for (int i = 0; i < count; i++) {
    if (!is_cursor_bitmap(bitmap_at(bitmaps, i))) {
      throw_argument_error(mouse, INVALID_SIZE, "cursorData");
      return 0;
    }
  }
  return 1;
}

static void send_bitmap(int cursor, void *data, int frame, int frames) {
  static uint32_t pixels[MAX_SIZE * MAX_SIZE];
  void *bitmap = bitmap_at(FIELD(data, CURSOR_BITMAPS, void *), frame);
  int width = BitmapDataObject_get_width(bitmap), height = BitmapDataObject_get_height(bitmap);
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      pixels[y * width + x] = BitmapDataObject_getPixel32(bitmap, x, y);
    }
  }
  Point hot_spot = FIELD(data, CURSOR_HOT_SPOT, Point);
  host_cursor_image(cursor, frame, frames, width, height, pixels, (int)hot_spot.x, (int)hot_spot.y,
                    FIELD(data, CURSOR_FRAME_RATE, double));
}

_Bool MouseDesktop_GetSupportsNativeCursorImpl(void *mouse) {
  (void)mouse;
  return 1;
}

void MouseDesktop_RegisterCursorImpl(void *mouse, void *name, void *data) {
  if (!check(mouse, name, data)) {
    return;
  }
  int cursor = look_up(name, 1);
  if (cursor < 0) {
    return;
  }
  int frames = FIELD(FIELD(data, CURSOR_BITMAPS, void *), VECTOR_LENGTH, int);
  for (int i = 0; i < frames; i++) {
    send_bitmap(cursor, data, i, frames);
  }
  if (cursor == in_use) {
    reflashed_cursor_refresh();
  }
}

void MouseDesktop_SetCursorImpl(void *mouse, void *name) {
  int cursor = name ? look_up(name, 0) : -1;
  // Throws for a name nobody registered: then the old cursor stays
  air_orig_SetCursorImpl(mouse, cursor >= 0 ? new_string("arrow") : name);
  in_use = cursor;
  reflashed_cursor_use(cursor);
}

void MouseDesktop_UnregisterCursorImpl(void *mouse, void *name) {
  PlayerToplevel_checkNull(FIELD(mouse, MOUSE_TOPLEVEL, void *), name, "name");
  int cursor = look_up(name, 0);
  if (cursor < 0) {
    return;
  }
  if (cursor == in_use) {
    in_use = -1;
    air_orig_SetCursorImpl(mouse, new_string("auto"));
    reflashed_cursor_use(-1);
  }
  free(names[cursor]);
  names[cursor] = NULL;
}

void *MouseClass_get_cursor(void *class) {
  return in_use >= 0 ? new_string(names[in_use]) : air_orig_get_cursor(class);
}

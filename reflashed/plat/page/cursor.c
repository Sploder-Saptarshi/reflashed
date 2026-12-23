/* The mouse cursor. AIR for iOS has none (CTPlayer::SupportsCursor and UpdateCursorImpl return false); the
   desktop player's PlatformPlayerBase::UpdateCursorImpl shows these WindowCursorType values: 2 pointing hand
   (buttons, links), 3 open hand, 4 I-beam (text), 0 or 5 hidden (Mouse.hide, mouse lock), 6 the movie's own;
   else the arrow. reflashed/retarget/weak-symbols.txt makes AIR's two definitions weak; the page sets the
   element's CSS cursor (host_cursor in src/player/host/cursor.ts). */
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"
void host_cursor(int type); /* a WindowCursorType, or 100 + n: the movie's own cursor n */
void host_cursor_image(int n, int frame, int frames, int w, int h, const uint32_t *argb, int hx, int hy,
                       double fps);
void *malloc(size_t);
void free(void *);
int strcmp(const char *, const char *);
char *strdup(const char *);

static int shown = 1, custom = -1,
           sent = -1; /* the type on show; the movie's cursor in use (Mouse.cursor = its name) */

static void send(int force) {
  int t = shown == 5 ? 0 : custom >= 0 && shown != 0 ? 100 + custom : shown;
  if (force || t != sent) {
    host_cursor(sent = t);
  }
}

void reflashed_cursor_show(int type) {
  shown = type;
  send(0);
} /* also from extif.c, after every mouse event */

_Bool CTPlayer_SupportsCursor(void *player) {
  (void)player;
  return 1;
}

_Bool CTPlayer_UpdateCursorImpl(void *player, int type) {
  (void)player;
  reflashed_cursor_show(type);
  return 1;
}

/* ---- Mouse.registerCursor: the movie's own cursors, which AIR for iOS drops (supportsNativeCursor false,
   and setting Mouse.cursor to a registered name throws #2008). reflashed/retarget/ir-patches.txt renames
   AIR's three definitions that stay in use; Mouse.cursor = a registered name shows the arrow to the player
   and the bitmap to the page. */
struct utf8 {
  const char *s;
  int n;
};

void *StUTF8String_construct(struct utf8 *u, void *str);
void *StUTF8String_destroy(struct utf8 *u);
void *AvmCore_newStringUTF8(void *core, const char *s, int n, _Bool strict);
unsigned BitmapDataObject_getPixel32(void *bd, int x, int y);
int BitmapDataObject_get_width(void *bd);
int BitmapDataObject_get_height(void *bd);
void *runtime_AIRRuntime_getRuntime(void);
void air_orig_SetCursorImpl(void *mouse, void *name);
void *air_orig_get_cursor(void *cls);

static struct {
  char *name;
} reg[256];

static int nreg;

static int find(const char *s) {
  for (int i = 0; i < nreg; i++) {
    if (reg[i].name && !strcmp(reg[i].name, s)) {
      return i;
    }
  }
  return -1;
}

static void *new_string(const char *s) {
  char *cp = *(char **)((char *)runtime_AIRRuntime_getRuntime() + 52);
  return AvmCore_newStringUTF8(*(void **)(cp + 60), s, -1, 0);
}

_Bool MouseDesktop_GetSupportsNativeCursorImpl(void *m) {
  (void)m;
  return 1;
}

void PlayerToplevel_checkNull(void *toplevel, void *p, const char *name);
void *ClassManifestBase_lazyInitClass(void *manifest, unsigned id);
void *AvmCore_toErrorString(void *core, const char *s);
void ClassClosure_throwError(void *cls, int id, void *a, void *b, void *c);
#define TOPLEVEL(m) \
  (*(char **)((char *)(m) + 8)) /* coreplayer::MouseDesktop's PlayerToplevel; its ClassManifest at 36 */

static void bad(void *m, int id,
                const char *param) { /* an ArgumentError (class 28 of the manifest, as in SetCursorImpl) */
  char *cp = *(char **)((char *)runtime_AIRRuntime_getRuntime() + 52);
  ClassClosure_throwError(ClassManifestBase_lazyInitClass(*(void **)(TOPLEVEL(m) + 36), 28), id,
                          AvmCore_toErrorString(*(void **)(cp + 60), param), NULL, NULL);
}

/* MouseCursorDataObject (armv7): hotSpot 16, frameRate 32, data (a Vector.<BitmapData>, its list at 24) 40 */
void MouseDesktop_RegisterCursorImpl(void *m, void *name, char *cd) {
  /* the checks of Flash Player's MouseDesktop::RegisterCursorImpl, in its order */
  PlayerToplevel_checkNull(TOPLEVEL(m), cd, "cursorData");
  PlayerToplevel_checkNull(TOPLEVEL(m), name, "name");
  char *vec = *(char **)(cd + 40);
  if (!vec) {
    return;
  }
  if (!*(int *)(vec + 28)) {
    bad(m, 2008, "cursorData");
    return;
  }
  double px_ = *(double *)(cd + 16), py_ = *(double *)(cd + 24);
  if (px_ < 0 || px_ > 31 || py_ < 0 || py_ > 31) {
    bad(m, 2008, "hotSpot");
    return;
  }
  for (int i = 0; i < *(int *)(vec + 28); i++) {
    void *bd = (void *)(*(uintptr_t *)(*(char **)(vec + 24) + 8 + i * 4) & ~(uintptr_t)7);
    int w = bd ? BitmapDataObject_get_width(bd) : 0, h = bd ? BitmapDataObject_get_height(bd) : 0;
    if (w < 1 || h < 1 || w > 32 || h > 32) {
      bad(m, 2004, "cursorData");
      return;
    }
  }
  struct utf8 u;
  StUTF8String_construct(&u, name);
  int k = u.s ? find(u.s) : -1;
  if (u.s && k < 0) {
    for (k = 0; k < nreg && reg[k].name; k++)
      ;
    if (k < 256) {
      reg[k].name = strdup(u.s);
      if (k == nreg) {
        nreg++;
      }
    } else {
      k = -1;
    }
  }
  StUTF8String_destroy(&u);
  if (k < 0) {
    return;
  }
  char *list = *(char **)(vec + 24);
  int n = *(int *)(vec + 28), hx = (int)*(double *)(cd + 16), hy = (int)*(double *)(cd + 24);
  for (int i = 0; list && i < n; i++) {
    void *bd = (void *)(*(uintptr_t *)(list + 8 + i * 4) & ~(uintptr_t)7);
    if (!bd) {
      continue;
    }
    int w = BitmapDataObject_get_width(bd), h = BitmapDataObject_get_height(bd);
    uint32_t *px = malloc((size_t)(w * h) * 4);
    if (!px) {
      return;
    }
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
        px[y * w + x] = BitmapDataObject_getPixel32(bd, x, y);
      }
    }
    host_cursor_image(k, i, n, w, h, px, hx, hy, *(double *)(cd + 32));
    free(px);
  }
  if (k == custom) {
    send(1);
  }
}

void MouseDesktop_SetCursorImpl(void *m, void *name) {
  int k = -1;
  if (name) {
    struct utf8 u;
    StUTF8String_construct(&u, name);
    if (u.s) {
      k = find(u.s);
    }
    StUTF8String_destroy(&u);
  }
  if (k >= 0) {
    name = new_string("arrow");
  }
  air_orig_SetCursorImpl(m, name); /* throws for a name nobody registered: the old cursor stays */
  custom = k;
  send(0);
}

void MouseDesktop_UnregisterCursorImpl(void *m, void *name) {
  PlayerToplevel_checkNull(TOPLEVEL(m), name, "name");
  struct utf8 u;
  StUTF8String_construct(&u, name);
  int k = u.s ? find(u.s) : -1;
  StUTF8String_destroy(&u);
  if (k < 0) {
    return;
  }
  if (k == custom) {
    custom = -1;
    air_orig_SetCursorImpl(m, new_string("auto"));
    send(0);
  }
  free(reg[k].name);
  reg[k].name = NULL;
}

void *MouseClass_get_cursor(void *cls) {
  return custom >= 0 ? new_string(reg[custom].name) : air_orig_get_cursor(cls);
}

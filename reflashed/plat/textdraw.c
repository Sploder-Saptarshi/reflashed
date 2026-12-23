/* Text fields: the selection, the caret and the desktop player's keys. AIR for iOS leaves these to the native
   UITextField over a focused field; tools/air/textdraw.py puts these calls into RichEdit::Draw where Flash
   Player 35 draws them, and sends RichEdit::HandleKeyPress here. Offsets are RichEdit's (armv7). */
#include <stdint.h>
#include <stddef.h>
size_t strlen(const char *);
#define I(p, o) (*(int *)((char *)(p) + (o)))
#define P(p, o) (*(void **)((char *)(p) + (o)))
#define B(p, o) (*(unsigned char *)((char *)(p) + (o)))

enum {
  RE_FLAGS = 8,
  RE_RECT = 16,
  RE_HSCROLL = 72,
  RE_LINES = 96,
  RE_CARET = 302,
  RE_DEV = 304,
  RE_SEL0 = 368,
  RE_SEL1 = 372,
  RE_SOBJ = 680
};

struct metrics {
  int f0, ascent, descent, f3, height;
};

void _ZN7EDevice8FillRectEiiii4SRGB(void *dev, int x0, int y0, int x1, int y1, unsigned rgb);
void _ZN7EDevice7TextOutEffP5ECharS1_i4SRGBPN7saffron16SSaffronRendererEP6RColor(void *dev, float x, float y,
                                                                                 void *ch, void *next, int n,
                                                                                 unsigned rgb, void *ren,
                                                                                 void *cx);
double _ZN8RichEdit8CalcXPosEiiPibS0_(void *re, int row, int col, int *a, _Bool b, int *c);
void _ZNK8RichEdit13IndexToRowColEiRiS0_(void *re, int idx, int *row, int *col);
_Bool _ZN8RichEdit10IsReadOnlyEv(void *re);
void _ZN8RichEdit14GetCursorColorEii(unsigned *ret, void *re, int edittype, int fmt);
int _ZNK7SObject10GetDisplayEv(void *so);
void *_ZN4MMgc9GCWeakRef3getEv(void *ref);

static int focused(void *re) {
  void *so = P(re, RE_SOBJ), *dl = so ? (void *)(uintptr_t)_ZNK7SObject10GetDisplayEv(so) : NULL;
  void *ref = dl ? P(dl, 828) : NULL; /* DisplayList's focus (a GCWeakRef) */
  return ref && _ZN4MMgc9GCWeakRef3getEv(ref) == so;
}

/* the selected columns [*a, *b) of a line; *b > numchars when the selection goes on after the line */
static int selected(void *re, int line, int *a, int *b) {
  int s0 = I(re, RE_SEL0), s1 = I(re, RE_SEL1);
  if (s0 == s1) {
    return 0;
  }
  if (s0 > s1) {
    int t = s0;
    s0 = s1;
    s1 = t;
  }
  int r0, c0, r1, c1;
  _ZNK8RichEdit13IndexToRowColEiRiS0_(re, s0, &r0, &c0);
  _ZNK8RichEdit13IndexToRowColEiRiS0_(re, s1, &r1, &c1);
  if (line < r0 || line > r1) {
    return 0;
  }
  *a = line == r0 ? c0 : 0;
  *b = line == r1 ? c1 : 0x7fffffff;
  return *b > *a;
}

static int xpos(void *re, int line, int col) {
  return (int)_ZN8RichEdit8CalcXPosEiiPibS0_(re, line, col, NULL, 0, NULL) - I(re, RE_HSCROLL);
}

void air_text_line(void *re, int line, int y, struct metrics *m) {
  int a, b;
  if (!selected(re, line, &a, &b)) {
    return;
  }
  int foc = focused(re); /* a field that loses the focus drops its selection unless it has
                            alwaysShowSelection; then it is grey */
  void *el = ((void **)P(re, RE_LINES))[line];
  int n = I(el, 28), more = b > n, *r = (int *)((char *)re + RE_RECT);
  int x0 = xpos(re, line, a), x1 = xpos(re, line, more ? n : b),
      y1 = y + (more ? m->height : m->ascent + m->descent);
  if (x0 < r[0]) {
    x0 = r[0];
  }
  if (x1 > r[1]) {
    x1 = r[1];
  }
  if (y < r[2]) {
    y = r[2];
  }
  if (y1 > r[3]) {
    y1 = r[3];
  }
  if (x1 > x0 && y1 > y) {
    _ZN7EDevice8FillRectEiiii4SRGB(P(re, RE_DEV), x0, y, x1, y1, foc ? 0xff000000u : 0xff555555u);
  }
}

void air_text_out(void *dev, float x, float y, char *ch, void *next, int n, unsigned rgb, void *ren, void *cx,
                  void *re, int line, int col) {
#define OUT _ZN7EDevice7TextOutEffP5ECharS1_i4SRGBPN7saffron16SSaffronRendererEP6RColor
  int a, b;
  if (!selected(re, line, &a, &b)) {
    OUT(dev, x, y, ch, next, n, rgb, ren, cx);
    return;
  }
  a -= col;
  if (b != 0x7fffffff) {
    b -= col;
  }
  if (a < 0) {
    a = 0;
  }
  if (b > n) {
    b = n;
  }
  int cut[4] = {0, a, b, n};
  if (a >= n || b <= 0) {
    OUT(dev, x, y, ch, next, n, rgb, ren, cx);
    return;
  }
  for (int i = 0; i < 3; i++) {
    int s = cut[i], e = cut[i + 1];
    if (e <= s) {
      continue;
    }
    float px =
        s ? (float)(_ZN8RichEdit8CalcXPosEiiPibS0_(re, line, col + s, NULL, 0, NULL) - I(re, RE_HSCROLL)) : x;
    OUT(dev, px, y, ch + s * 6, e < n ? ch + e * 6 : next, e - s, i == 1 ? 0xffffffffu : rgb, ren, cx);
  }
}

void air_text_caret(void *re, int line, int y, struct metrics *m) {
  if (!B(re, RE_CARET) || I(re, RE_SEL0) != I(re, RE_SEL1) || (I(re, RE_FLAGS) & 0x10000)) {
    return;
  }
  if (_ZN8RichEdit10IsReadOnlyEv(re)) {
    return;
  }
  int row, col;
  _ZNK8RichEdit13IndexToRowColEiRiS0_(re, I(re, RE_SEL0), &row, &col);
  if (row != line) {
    return;
  }
  int *r = (int *)((char *)re + RE_RECT), x = xpos(re, line, col);
  if (x > r[1]) {
    x = r[1];
  }
  if (x < r[0]) {
    x = r[0];
  }
  char *el = ((char **)P(re, RE_LINES))[line];
  int n = I(el, 28), k = col < n ? col : n - 1;
  int fmt = k >= 0 ? *(unsigned short *)(*(char **)(el + 4) + k * 6 + 2) : -1;
  unsigned rgb = 0;
  _ZN8RichEdit14GetCursorColorEii(&rgb, re, 0, fmt);
  void *dev = P(re, RE_DEV);
  (*(void (***)(void *, int, int, int, int, unsigned, _Bool))dev)[5](dev, x, y, x, y + m->ascent + m->descent,
                                                                     rgb, 1);
}

/* ---- keys: RichEdit has the Mac player's bindings (Alt+arrow a word, Command+arrow or Home/End the line or
   the text); this gives it the Windows player's */
struct flashkey {
  int code, f4;
  unsigned char special, shift, control, alt, command, f13, f14, f15;
  int f16, f20;
};

enum {
  LEFT = 1,
  RIGHT = 2,
  HOME = 3,
  END = 4,
  INSERT = 5,
  DEL = 6,
  BACK = 8,
  CUT = 9,
  COPY = 10,
  PASTE = 11,
  ALL = 12
};

static struct flashkey edit_key(struct flashkey k,
                                _Bool text) { /* the clipboard's keys; the Insert ones work in text only */
  if (k.special) {
    if (!text) {
      return k;
    }
    if (k.control && k.code == INSERT) {
      k.code = COPY;
      k.control = 0;
    } else if (!k.control && k.shift && k.code == INSERT) {
      k.code = PASTE;
      k.shift = 0;
    } else if (!k.control && k.shift && k.code == DEL) {
      k.code = CUT;
      k.shift = 0;
    }
  } else if (k.control && !k.alt) {
    int c = k.code | 32;
    int cmd = c == 'a' ? ALL : c == 'c' ? COPY : c == 'v' ? PASTE : c == 'x' ? CUT : 0;
    if (cmd) {
      k.code = cmd;
      k.special = 1;
      k.control = k.shift = 0;
    }
  }
  return k;
}

_Bool air_orig_RichEditKey(void *re, const struct flashkey *k);

_Bool _ZN8RichEdit14HandleKeyPressERK8FlashKey(void *re, const struct flashkey *k0) {
  struct flashkey k = edit_key(*k0, 1);
  if (k.special) {
    if (k.code == 13) {
      k.shift = 0;
    }
    if (k.control) {
      if (k.code == LEFT || k.code == RIGHT || k.code == DEL || k.code == BACK) {
        k.control = 0;
        k.alt = 1;
      } /* a word */
      else if (k.code == HOME || k.code == END) {
        k.control = 0; /* the text */
      }
    } else if (k.code == HOME || k.code == END) {
      k.code = k.code == HOME ? LEFT : RIGHT;
      k.command = 1;
    } /* the line */
  } else if (k.control && !k.alt) {
    return 0;
  }
  return air_orig_RichEditKey(re, &k);
}

/* without a text field the focused object gets cut, copy, paste and selectAll events; without a focus nobody
 * does */
_Bool air_orig_ViewKey(void *view, const struct flashkey *k, _Bool b, int *n);

_Bool _ZN10coreplayer4View14HandleKeyPressERK8FlashKeybPi(void *view, const struct flashkey *k, _Bool b,
                                                          int *n) {
  struct flashkey e = edit_key(*k, 0);
  return air_orig_ViewKey(view, &e, b, n);
}

/* ---- the Edit menu of a selectable text field (plat/extif.c). Items: bit 0 Cut, 1 Copy, 2 Paste, 3 Delete,
   4 Select All; the enabled ones as in Flash Player: a password can't be copied, a read-only field can't
   change. Paste is left to the page (is there a clipboard?), so its bit only says the field takes one. */
int air_edit_items(void *re) {
  int f = I(re, RE_FLAGS), sel = I(re, RE_SEL0) != I(re, RE_SEL1), secret = f & 16,
      ro = _ZN8RichEdit10IsReadOnlyEv(re);
  return (sel && !secret && !ro) | (sel && !secret) << 1 | !ro << 2 | (sel && !ro) << 3 | 1 << 4;
}

void air_edit_do(void *re, int item) {
  static const int codes[5] = {9, 10, 11, 6, 12}; /* the keys HandleKeyPress knows: CUT COPY PASTE DEL ALL */
  if (item < 0 || item > 4 || !(air_edit_items(re) >> item & 1)) {
    return;
  }
  struct flashkey k = {.code = codes[item], .special = 1};
  air_orig_RichEditKey(re, &k);
}

/* AIR for iOS shows password fields through the native control; false: RichEdit draws its own asterisks */
_Bool _ZN12CTViewClient34PlatformHasHandlerForPasswordFieldEv(void *vc) {
  (void)vc;
  return 0;
}

/* ---- the clipboard (stubs in AIR for iOS): the page's, through src/player/host/system.ts */
int host_clipboard_get(char *buf, int n);
void host_clipboard_set(const char *utf8);
void *_ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(size_t n, int opts);
void *malloc(size_t);
void free(void *);

/* text is UTF-8 from SWF 6 on and Latin-1 before; the caller frees the result with MMgc::SystemDelete */
char *_ZN18PlatformEClipboard12GetClipboardEi(void *self, int version) {
  (void)self;

  enum { MAX = 1 << 20 };

  char *b = malloc(MAX), *r = NULL;
  if (!b) {
    return NULL;
  }
  int n = host_clipboard_get(b, MAX);
  if (n > 0) {
    if (n >= MAX) {
      n = MAX - 1;
    }
    while (n && (b[n] & 0xc0) == 0x80) {
      n--; /* a whole character at the cut */
    }
    b[n] = 0;
    n = (int)strlen(b);
    if ((r = _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE((size_t)n + 1, 0))) {
      char *o = r;
      for (unsigned char *s = (unsigned char *)b; *s;) {
        if (version > 5 || *s < 0x80) {
          *o++ = (char)*s++;
        } else {
          *o++ = (*s & 0xfc) == 0xc0 ? (char)(*s << 6 | (s[1] & 0x3f)) : '?';
          for (s++; (*s & 0xc0) == 0x80; s++)
            ;
        }
      }
      *o = 0;
    }
  }
  free(b);
  return r;
}

void _ZN18PlatformEClipboard12SetClipboardEPKci(const char *s, int version) {
  if (!s) {
    return;
  }
  if (version > 5) {
    host_clipboard_set(s);
    return;
  }
  char *b = malloc(strlen(s) * 2 + 1), *o = b;
  if (!b) {
    return;
  }
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c < 0x80) {
      *o++ = (char)c;
    } else {
      *o++ = (char)(0xc0 | c >> 6);
      *o++ = (char)(0x80 | (c & 0x3f));
    }
  }
  *o = 0;
  host_clipboard_set(b);
  free(b);
}

void _ZN18PlatformEClipboard20SetRichTextClipboardEPKcS1_(void *self, const char *rich, const char *text) {
  (void)self;
  (void)rich;
  if (text) {
    host_clipboard_set(text);
  }
}

_Bool _ZN18PlatformEClipboard8CanPasteEv(void) {
  char c;
  return host_clipboard_get(&c, 1) > 0;
}

/* AIR for iOS scrolls a text field's text with a drag; true: pressing places the caret and dragging selects,
 * as on the desktop */
_Bool _ZN12CTViewClient37PlatformAllowsScrollWithTextSelectionEv(void *vc) {
  (void)vc;
  return 1;
}

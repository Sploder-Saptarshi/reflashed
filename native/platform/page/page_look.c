// How the page wants the movie shown: the HTML parameters scale, salign and bgcolor, wmode=transparent, and
// Ruffle's options forceScale and forceAlign.
#include "page.h"

// The word at DISPLAY_LIST_SCALE
enum { SCALE_BITS = 15, LEFT = 16, RIGHT = 32, TOP = 64, BOTTOM = 128, ALIGN_BITS = 240 };

enum { TRANSPARENT_WINDOW = 5 };  // View::GetRenderMode

// A page's background colour goes before the movie's own
enum { MOVIES_PRIORITY = 1, PAGES_PRIORITY = 2 };

// apple/UIKit/UIDevice.m: the element's size in CSS pixels, and the display's pixels in one
extern float fw_screen_size[3];
void CorePlayer_SetContentsScaleFactor(void *player, float factor);
void DisplayList_SetBackgroundColor(void *display_list, uint32_t argb, int priority);
void DisplayList_SetCamera(void *display_list, int quality);
void air_orig_SetCamera(void *display_list, int quality);
int View_GetRenderMode(void *view);

static int lower(int c) {
  return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

_Bool reflashed_same_word(const char *text, const char *lower_case) {
  while (*lower_case && lower(*text) == *lower_case) {
    text++;
    lower_case++;
  }
  return !*text && !*lower_case;
}

static int scale_bits(const char *scale) {
  return reflashed_same_word(scale, "noborder")   ? 1
         : reflashed_same_word(scale, "exactfit") ? 2
         : reflashed_same_word(scale, "noscale")  ? 3
                                                  : 0;
}

static int align_bits(const char *salign) {
  int bits = 0;
  for (; *salign; salign++) {
    switch (lower(*salign)) {
    case 'l': bits |= LEFT; break;
    case 'r': bits |= RIGHT; break;
    case 't': bits |= TOP; break;
    case 'b': bits |= BOTTOM; break;
    }
  }
  return bits;
}

static int hex_digit(char c) {
  int l = lower(c);
  return l >= '0' && l <= '9' ? l - '0' : l >= 'a' && l <= 'f' ? l - 'a' + 10 : -1;
}

// #RRGGBB, as the plug-in: anything else is ignored
static _Bool parse_color(const char *text, uint32_t *argb) {
  uint32_t value = 0;
  int digits = 0;
  if (*text == '#') {
    text++;
  }
  for (; *text; text++, digits++) {
    int digit = hex_digit(*text);
    if (digit < 0) {
      return 0;
    }
    value = value << 4 | digit;
  }
  *argb = value | 0xff000000;
  return digits == 6;
}

// forceScale and forceAlign, which sites set for Ruffle (Newgrounds): the page's scale mode or alignment
// stays, whatever the movie sets. Flash had no such thing
static struct {
  int mask, bits;  // which bits of DISPLAY_LIST_SCALE stay, and what they are
} forced;

static void set_scale_bits(char *display_list, int mask, int bits) {
  int *word = &FIELD(display_list, DISPLAY_LIST_SCALE, int);
  *word = (*word & ~mask) | bits;
  forced.bits = *word & forced.mask;
}

void reflashed_look_set_scale(char *display_list, const char *scale) {
  set_scale_bits(display_list, SCALE_BITS, scale_bits(scale));
}

void reflashed_look_set_align(char *display_list, const char *salign) {
  set_scale_bits(display_list, ~SCALE_BITS, align_bits(salign));
}

void reflashed_look_force(char *display_list, _Bool scale, _Bool align) {
  forced.mask = (scale ? SCALE_BITS : 0) | (align ? ALIGN_BITS : 0);
  forced.bits = FIELD(display_list, DISPLAY_LIST_SCALE, int) & forced.mask;
}

// Every setter of the scale mode or alignment writes the word, then calls this
void DisplayList_SetCamera(void *display_list, int quality) {
  int *word = &FIELD(display_list, DISPLAY_LIST_SCALE, int);
  if ((*word ^ forced.bits) & forced.mask) {
    *word = (*word & ~forced.mask) | forced.bits;
    if (forced.mask == (SCALE_BITS | ALIGN_BITS)) {
      return;
    }
  }
  air_orig_SetCamera(display_list, quality);
}

_Bool reflashed_look_set_background(char *display_list, const char *color) {
  uint32_t argb;
  if (!parse_color(color, &argb)) {
    return 0;
  }
  DisplayList_SetBackgroundColor(display_list, argb, PAGES_PRIORITY);
  return 1;
}

// The window's render mode as the rasterizer and the presentation see it
int reflashed_view_mode(char *view) {
  char *display_list = FIELD(view, VIEW_DISPLAY_LIST, char *);
  return display_list && display_list[DISPLAY_LIST_TRANSPARENT] ? TRANSPARENT_WINDOW
                                                                : View_GetRenderMode(view);
}

// On a dense display the player draws into all of its pixels (AIR's "high" resolution), where an iPad app's
// stage is that many pixels wide. Flash Player in a browser keeps the stage in CSS pixels and draws it dense:
// its contents scale factor, which AIR for iOS never sets. Without it a noScale movie shows small in a corner
void reflashed_look_set_density(void *player) {
  float density = fw_screen_size[2];
  CorePlayer_SetContentsScaleFactor(player, density > 1 ? density : 1);
}

// The word at DISPLAY_LIST_SCALE: black bars (letterbox) are the page's
int reflashed_look_scale_word(const char *display_list) {
  return FIELD(display_list, DISPLAY_LIST_SCALE, int);
}

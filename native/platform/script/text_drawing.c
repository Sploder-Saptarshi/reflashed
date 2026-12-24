// The selection and the caret of text fields. native/retarget/text_selection.py puts these calls into
// RichEdit::Draw where Flash Player 35 draws them.
#include <stddef.h>
#include "text_fields.h"

typedef struct {
  int left, right, top, bottom;
} Rect;

typedef struct {
  int unused, ascent, descent, unused2, height;
} LineMetrics;

// A line's text
#define LINE_CHARACTERS 4
#define LINE_LENGTH 28

enum { CHARACTER_SIZE = 6, CHARACTER_FORMAT = 2 };

#define DISPLAY_LIST_FOCUS 828  // GCWeakRef to an object on the stage

enum { BLACK = 0xff000000u, GREY = 0xff555555u, WHITE = 0xffffffffu };

// EDevice's virtual function
typedef void DrawLine(void *device, int x0, int y0, int x1, int y1, unsigned color, _Bool);

enum { DRAW_LINE = 5 };

void EDevice_FillRect(void *device, int x0, int y0, int x1, int y1, unsigned color);
void EDevice_TextOut(void *device, float x, float y, void *characters, void *next, int count, unsigned color,
                     void *renderer, void *context);
double RichEdit_CalcXPos(void *edit, int line, int column, int *a, _Bool b, int *c);
void RichEdit_IndexToRowCol(void *edit, int index, int *line, int *column);
void RichEdit_GetCursorColor(unsigned *color, void *edit, int type, int format);
int SObject_GetDisplay(void *object);
void *GCWeakRef_get(void *reference);

static int smaller(int a, int b) {
  return a < b ? a : b;
}

static int larger(int a, int b) {
  return a > b ? a : b;
}

static _Bool has_focus(void *edit) {
  void *object = FIELD(edit, EDIT_OBJECT, void *);
  void *display_list = object ? (void *)(uintptr_t)SObject_GetDisplay(object) : NULL;
  void *focus = display_list ? FIELD(display_list, DISPLAY_LIST_FOCUS, void *) : NULL;
  return focus && GCWeakRef_get(focus) == object;
}

// Columns [from, to) of a line; to is END_OF_LINE when the selection goes on after it
typedef struct {
  int from, to;
} Columns;

enum { END_OF_LINE = 0x7fffffff };

static _Bool selected_columns(void *edit, int line, Columns *columns) {
  if (!has_selection(edit)) {
    return 0;
  }
  int anchor = FIELD(edit, EDIT_ANCHOR, int), caret = FIELD(edit, EDIT_CARET, int);
  int first_line, first_column, last_line, last_column;
  RichEdit_IndexToRowCol(edit, smaller(anchor, caret), &first_line, &first_column);
  RichEdit_IndexToRowCol(edit, larger(anchor, caret), &last_line, &last_column);
  if (line < first_line || line > last_line) {
    return 0;
  }
  columns->from = line == first_line ? first_column : 0;
  columns->to = line == last_line ? last_column : END_OF_LINE;
  return columns->to > columns->from;
}

static double x_of(void *edit, int line, int column) {
  return RichEdit_CalcXPos(edit, line, column, NULL, 0, NULL);
}

static int pixel_x_of(void *edit, int line, int column) {
  return (int)x_of(edit, line, column) - FIELD(edit, EDIT_SCROLLED_X, int);
}

static void *line_at(void *edit, int line) {
  return FIELD(edit, EDIT_LINES, void **)[line];
}

// Before a line's text: the selection's background. A field that loses the focus drops its selection unless
// it has alwaysShowSelection; then it is grey
void reflashed_text_line(void *edit, int line, int y, const LineMetrics *metrics) {
  Columns selected;
  if (!selected_columns(edit, line, &selected)) {
    return;
  }
  int length = FIELD(line_at(edit, line), LINE_LENGTH, int);
  _Bool goes_on = selected.to > length;
  Rect clip = FIELD(edit, EDIT_CLIP, Rect);
  int left = larger(pixel_x_of(edit, line, selected.from), clip.left);
  int right = smaller(pixel_x_of(edit, line, goes_on ? length : selected.to), clip.right);
  int top = larger(y, clip.top);
  int bottom = smaller(y + (goes_on ? metrics->height : metrics->ascent + metrics->descent), clip.bottom);
  if (right > left && bottom > top) {
    unsigned color = has_focus(edit) ? BLACK : GREY;
    EDevice_FillRect(FIELD(edit, EDIT_DEVICE, void *), left, top, right, bottom, color);
  }
}

// In place of a run of text's EDevice::TextOut: selected characters are white
void reflashed_text_out(void *device, float x, float y, char *characters, void *next, int count,
                        unsigned color, void *renderer, void *context, void *edit, int line, int column) {
  Columns selected;
  int from = count, to = count;
  if (selected_columns(edit, line, &selected)) {
    from = larger(selected.from - column, 0);
    to = selected.to == END_OF_LINE ? count : smaller(selected.to - column, count);
  }
  if (from >= count || to <= 0) {
    EDevice_TextOut(device, x, y, characters, next, count, color, renderer, context);
    return;
  }
  const int cuts[] = {0, from, to, count};
  for (int part = 0; part < 3; part++) {
    int start = cuts[part], end = cuts[part + 1];
    if (end <= start) {
      continue;
    }
    float part_x = start ? (float)(x_of(edit, line, column + start) - FIELD(edit, EDIT_SCROLLED_X, int)) : x;
    EDevice_TextOut(device, part_x, y, characters + start * CHARACTER_SIZE,
                    end < count ? characters + end * CHARACTER_SIZE : next, end - start,
                    part == 1 ? WHITE : color, renderer, context);
  }
}

// The format of the character at a column, or of the line's last; -1 in an empty line
static int format_at(void *line, int column) {
  int index = smaller(column, FIELD(line, LINE_LENGTH, int) - 1);
  char *characters = FIELD(line, LINE_CHARACTERS, char *);
  return index >= 0 ? FIELD(characters, index * CHARACTER_SIZE + CHARACTER_FORMAT, uint16_t) : -1;
}

// After a line's text
void reflashed_text_caret(void *edit, int line, int y, const LineMetrics *metrics) {
  if (!FIELD(edit, EDIT_CARET_IS_ON, _Bool) || has_selection(edit) ||
      (FIELD(edit, EDIT_FLAGS, int) & SHOWS_NO_CARET) || RichEdit_IsReadOnly(edit)) {
    return;
  }
  int caret_line, column;
  RichEdit_IndexToRowCol(edit, FIELD(edit, EDIT_ANCHOR, int), &caret_line, &column);
  if (caret_line != line) {
    return;
  }
  Rect clip = FIELD(edit, EDIT_CLIP, Rect);
  int x = larger(smaller(pixel_x_of(edit, line, column), clip.right), clip.left);
  unsigned color = 0;
  RichEdit_GetCursorColor(&color, edit, 0, format_at(line_at(edit, line), column));
  void *device = FIELD(edit, EDIT_DEVICE, void *);
  FIELD(device, 0, DrawLine **)[DRAW_LINE](device, x, y, x, y + metrics->ascent + metrics->descent, color, 1);
}

// AIR for iOS shows password fields through the native control; false: RichEdit draws its own asterisks
_Bool CTViewClient_PlatformHasHandlerForPasswordField(void *view_client) {
  (void)view_client;
  return 0;
}

// AIR for iOS scrolls a text field's text with a drag; true: pressing places the caret and dragging selects,
// as on the desktop
_Bool CTViewClient_PlatformAllowsScrollWithTextSelection(void *view_client) {
  (void)view_client;
  return 1;
}

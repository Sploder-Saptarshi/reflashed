// Bitmap contexts, drawn in software: RGBA8 premultiplied, y upwards as in Quartz. The page draws the glyphs.
#include "CoreGraphics.h"

void host_glyphs(const char *font, float size, const unsigned short *glyphs, const float *positions,
                 int count, const float *matrix, float red, float green, float blue, float alpha, void *rgba,
                 int width, int height, int stride);
float sqrtf(float);

static float smaller(float a, float b) {
  return a < b ? a : b;
}

static float larger(float a, float b) {
  return a > b ? a : b;
}

// ---- The context and its state

Context *CGBitmapContextCreate(void *pixels, size_t width, size_t height, size_t bits_per_component,
                               size_t stride, void *color_space, unsigned info) {
  (void)bits_per_component;
  (void)color_space;
  Context *context = calloc(1, sizeof *context);
  context->references = 1;
  context->width = (int)width;
  context->height = (int)height;
  context->stride = stride ? (int)stride : (int)width * 4;
  context->info = info;
  context->owns_pixels = !pixels;
  context->pixels = pixels ? pixels : calloc((size_t)context->stride, height);
  context->state = (GraphicsState){
      .transform = CGAffineTransformIdentity,
      .clip = CGRectMake(0, 0, width, height),
      .fill = {.alpha = 1},
      .stroke = {.alpha = 1},
      .font_size = 12,
      .text_matrix = CGAffineTransformIdentity,
  };
  return context;
}

Image *CGBitmapContextCreateImage(Context *context) {
  size_t size = (size_t)context->stride * context->height;
  Image *image = calloc(1, sizeof *image);
  image->references = 1;
  image->width = context->width;
  image->height = context->height;
  image->stride = context->stride;
  image->bits_per_pixel = 32;
  image->info = context->info;
  image->pixels = malloc(size);
  image->owns_pixels = YES;
  memcpy(image->pixels, context->pixels, size);
  return image;
}

void CGContextRelease(Context *context) {
  if (context && --context->references == 0) {
    if (context->owns_pixels) {
      free(context->pixels);
    }
    [context->state.font release];
    free(context);
  }
}

void CGContextSaveGState(Context *context) {
  if (context->saved_count < MAX_SAVED_STATES) {
    context->saved[context->saved_count++] = context->state;
    [context->state.font retain];
  }
}

void CGContextRestoreGState(Context *context) {
  if (context->saved_count > 0) {
    [context->state.font release];
    context->state = context->saved[--context->saved_count];
  }
}

void CGContextConcatCTM(Context *context, CGAffineTransform transform) {
  context->state.transform = CGAffineTransformConcat(transform, context->state.transform);
}

void CGContextTranslateCTM(Context *context, CGFloat x, CGFloat y) {
  context->state.transform = CGAffineTransformTranslate(context->state.transform, x, y);
}

void CGContextScaleCTM(Context *context, CGFloat x, CGFloat y) {
  context->state.transform = CGAffineTransformScale(context->state.transform, x, y);
}

void CGContextClipToRect(Context *context, CGRect rect) {
  CGRect added = CGRectApplyAffineTransform(rect, context->state.transform), old = context->state.clip;
  CGFloat left = larger(added.origin.x, old.origin.x),
          right = smaller(CGRectGetMaxX(added), CGRectGetMaxX(old));
  CGFloat bottom = larger(added.origin.y, old.origin.y),
          top = smaller(CGRectGetMaxY(added), CGRectGetMaxY(old));
  context->state.clip = CGRectMake(left, bottom, larger(right - left, 0), larger(top - bottom, 0));
}

void CGContextSetRGBFillColor(Context *context, CGFloat red, CGFloat green, CGFloat blue, CGFloat alpha) {
  context->state.fill = (Color){red, green, blue, alpha};
}

void CGContextSetRGBStrokeColor(Context *context, CGFloat red, CGFloat green, CGFloat blue, CGFloat alpha) {
  context->state.stroke = (Color){red, green, blue, alpha};
}

void CGContextFlush(Context *context) {
  (void)context;
}

// ---- Shapes

// NULL if it is clipped away
static unsigned char *pixel_at(const Context *context, int x, int y) {
  const CGRect clip = context->state.clip;
  if (x < clip.origin.x || y < clip.origin.y || x >= CGRectGetMaxX(clip) || y >= CGRectGetMaxY(clip)) {
    return 0;
  }
  if (x < 0 || y < 0 || x >= context->width || y >= context->height) {
    return 0;
  }
  return context->pixels + (size_t)(context->height - 1 - y) * context->stride + x * 4;
}

// `source` is premultiplied, of 255
static void put_over(unsigned char *pixel, const float source[4], float alpha) {
  for (int i = 0; i < 4; i++) {
    pixel[i] = (unsigned char)(source[i] + pixel[i] * (1 - alpha) + 0.5f);
  }
}

static void paint(const Context *context, int x, int y, Color color) {
  unsigned char *pixel = pixel_at(context, x, y);
  if (pixel && color.alpha > 0) {
    float alpha = color.alpha;
    put_over(
        pixel,
        (float[4]){color.red * alpha * 255, color.green * alpha * 255, color.blue * alpha * 255, alpha * 255},
        alpha);
  }
}

static int to_nearest(float value) {
  return (int)(value + 0.5f);
}

void CGContextFillRect(Context *context, CGRect rect) {
  CGRect area = CGRectApplyAffineTransform(rect, context->state.transform);
  int left = to_nearest(area.origin.x), right = to_nearest(CGRectGetMaxX(area));
  int bottom = to_nearest(area.origin.y), top = to_nearest(CGRectGetMaxY(area));
  for (int y = bottom; y < top; y++) {
    for (int x = left; x < right; x++) {
      paint(context, x, y, context->state.fill);
    }
  }
}

// Each two points are a line
void CGContextStrokeLineSegments(Context *context, const CGPoint *points, size_t count) {
  for (size_t i = 0; i + 1 < count; i += 2) {
    CGPoint from = CGPointApplyAffineTransform(points[i], context->state.transform);
    CGPoint to = CGPointApplyAffineTransform(points[i + 1], context->state.transform);
    float width = to.x - from.x, height = to.y - from.y;
    int steps = (int)sqrtf(width * width + height * height) + 1;
    for (int step = 0; step <= steps; step++) {
      float share = (float)step / steps;
      paint(context, (int)(from.x + width * share), (int)(from.y + height * share), context->state.stroke);
    }
  }
}

// AIR calls it, but none of what would add to a path: there is never one to draw
void CGContextDrawPath(Context *context, int mode) {
  (void)context;
  (void)mode;
}

// ---- Images

// Premultiplied
static void read_pixel(const Image *image, int x, int y, float rgba[4]) {
  const unsigned char *bytes = image->pixels + (size_t)y * image->stride + x * (image->bits_per_pixel / 8);
  const unsigned info = image->info & ALPHA_INFO;
  if ((image->info & BYTE_ORDER) == LITTLE_ENDIAN_32) {
    rgba[0] = bytes[2], rgba[1] = bytes[1], rgba[2] = bytes[0], rgba[3] = bytes[3];
  } else if (info == ALPHA_FIRST_PREMULTIPLIED || info == ALPHA_FIRST || info == UNUSED_FIRST) {
    rgba[0] = bytes[1], rgba[1] = bytes[2], rgba[2] = bytes[3], rgba[3] = bytes[0];
  } else {
    rgba[0] = bytes[0], rgba[1] = bytes[1], rgba[2] = bytes[2], rgba[3] = bytes[3];
  }
  if (info == NO_ALPHA || info == UNUSED_LAST || info == UNUSED_FIRST) {
    rgba[3] = 255;
  }
}

// Each pixel of the target is mapped back into the image, and gets the nearest one there
void CGContextDrawImage(Context *context, CGRect rect, Image *image) {
  if (!image || !image->pixels) {
    return;
  }
  // from the image as a square of 1 x 1 to the context
  CGAffineTransform to_rect = CGAffineTransformMake(rect.size.width, 0, 0, rect.size.height, rect.origin.x,
                                                    rect.origin.y);
  CGAffineTransform transform = CGAffineTransformConcat(to_rect, context->state.transform);
  CGAffineTransform inverse = CGAffineTransformInvert(transform);
  CGRect area = CGRectApplyAffineTransform(CGRectMake(0, 0, 1, 1), transform);
  int right = (int)(CGRectGetMaxX(area) + 0.999f), top = (int)(CGRectGetMaxY(area) + 0.999f);
  for (int y = (int)area.origin.y; y < top; y++) {
    for (int x = (int)area.origin.x; x < right; x++) {
      unsigned char *pixel = pixel_at(context, x, y);
      CGPoint at = CGPointApplyAffineTransform((CGPoint){x + 0.5f, y + 0.5f}, inverse);
      if (!pixel || at.x < 0 || at.y < 0 || at.x >= 1 || at.y >= 1) {
        continue;
      }
      float rgba[4];
      read_pixel(image, (int)(at.x * image->width), image->height - 1 - (int)(at.y * image->height), rgba);
      put_over(pixel, rgba, rgba[3] / 255.0f);
    }
  }
}

// ---- Text

void CGContextSetFont(Context *context, id font) {
  [font retain];
  [context->state.font release];
  context->state.font = font;
}

void CGContextSetFontSize(Context *context, CGFloat size) {
  context->state.font_size = size;
}

void CGContextSetCharacterSpacing(Context *context, CGFloat spacing) {
  context->state.character_spacing = spacing;
}

// Glyphs are always filled
void CGContextSetTextDrawingMode(Context *context, int mode) {
  (void)context;
  (void)mode;
}

void CGContextSetTextMatrix(Context *context, CGAffineTransform matrix) {
  context->state.text_matrix = matrix;
}

void CGContextSetTextPosition(Context *context, CGFloat x, CGFloat y) {
  context->state.text_position = (CGPoint){x, y};
}

void CGContextShowGlyphsAtPositions(Context *context, const unsigned short *glyphs, const CGPoint *positions,
                                    size_t count) {
  const GraphicsState *state = &context->state;
  CGPoint *on_page = malloc(count * sizeof(CGPoint) + 8);  // y downwards
  for (size_t i = 0; i < count; i++) {
    CGPoint at = CGPointApplyAffineTransform(positions[i], state->text_matrix);
    at = CGPointApplyAffineTransform(at, state->transform);
    on_page[i] = (CGPoint){at.x, context->height - at.y};
  }
  CGAffineTransform transform = CGAffineTransformConcat(state->text_matrix, state->transform);
  const float matrix[6] = {transform.a, transform.b, transform.c, transform.d, 0, 0};
  const char *font = state->font ? fw_utf8(((FWCGFont *)state->font)->_name) : "Helvetica";
  // host_glyphs writes R, G, B, A in byte order: for AIR's text bitmaps, which are BGRA in memory, it gets
  // the colour with red and blue swapped
  Color color = state->fill;
  if ((context->info & BYTE_ORDER) == LITTLE_ENDIAN_32) {
    color = (Color){color.blue, color.green, color.red, color.alpha};
  }
  host_glyphs(font, state->font_size, glyphs, (const float *)on_page, (int)count, matrix, color.red,
              color.green, color.blue, color.alpha, context->pixels, context->width, context->height,
              context->stride);
  free(on_page);
}

void CGContextShowGlyphsWithAdvances(Context *context, const unsigned short *glyphs, const CGSize *advances,
                                     size_t count) {
  CGPoint *positions = malloc(count * sizeof(CGPoint) + 8);
  CGPoint at = context->state.text_position;
  for (size_t i = 0; i < count; i++) {
    positions[i] = at;
    at.x += advances[i].width + context->state.character_spacing;
    at.y += advances[i].height;
  }
  CGContextShowGlyphsAtPositions(context, glyphs, positions, count);
  context->state.text_position = at;
  free(positions);
}

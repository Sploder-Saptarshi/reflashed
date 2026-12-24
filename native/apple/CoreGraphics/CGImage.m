// Images, their data providers and colour spaces. The page decodes and encodes them.
#include "CoreGraphics.h"

// returns an image id, its size in `size`; 0 on failure
int host_image_decode(const void *bytes, int length, int size[2]);
// premultiplied RGBA, then releases the id
void host_image_pixels(int image, void *rgba);
// malloc'ed PNG in *png, length returned
int host_png_encode(const void *rgba, int width, int height, void **png);

void *CGImageRetain(Image *image) {
  if (image) {
    image->references++;
  }
  return image;
}

void CGImageRelease(Image *image) {
  if (image && --image->references == 0) {
    if (image->owns_pixels) {
      free(image->pixels);
    }
    [image->provider release];
    free(image);
  }
}

size_t CGImageGetWidth(Image *image) {
  return image ? image->width : 0;
}

size_t CGImageGetHeight(Image *image) {
  return image ? image->height : 0;
}

unsigned CGImageGetAlphaInfo(Image *image) {
  return image ? image->info & ALPHA_INFO : 0;
}

// Providers are NSData
id CGDataProviderCreateWithCFData(id data) {
  return [data retain];
}

void CGDataProviderRelease(id provider) {
  [provider release];
}

Image *CGImageCreate(size_t width, size_t height, size_t bits_per_component, size_t bits_per_pixel,
                     size_t stride, void *color_space, unsigned info, id provider, const CGFloat *decode,
                     BOOL interpolates, int intent) {
  (void)bits_per_component;
  (void)color_space;
  (void)decode;
  (void)interpolates;
  (void)intent;
  Image *image = calloc(1, sizeof *image);
  image->references = 1;
  image->width = (int)width;
  image->height = (int)height;
  image->stride = (int)stride;
  image->bits_per_pixel = (int)bits_per_pixel;
  image->info = info;
  image->provider = [provider retain];
  image->pixels = (unsigned char *)[provider bytes];
  return image;
}

void *fw_cgimage_decode(const void *bytes, unsigned length) {
  int size[2];
  int decoded = host_image_decode(bytes, (int)length, size);
  if (!decoded) {
    return 0;
  }
  Image *image = calloc(1, sizeof *image);
  image->references = 1;
  image->width = size[0];
  image->height = size[1];
  image->stride = size[0] * 4;
  image->bits_per_pixel = 32;
  image->info = ALPHA_LAST_PREMULTIPLIED;
  image->pixels = malloc((size_t)image->stride * image->height);
  image->owns_pixels = YES;
  host_image_pixels(decoded, image->pixels);
  return image;
}

id fw_cgimage_png(Image *image) {
  if (!image) {
    return nil;
  }
  void *png = 0;
  int length = host_png_encode(image->pixels, image->width, image->height, &png);
  return length > 0 ? [NSData dataWithBytesNoCopy:png length:length freeWhenDone:YES] : nil;
}

static char rgb_space[4];

void *CGColorSpaceCreateDeviceRGB(void) {
  return rgb_space;
}

void CGColorSpaceRelease(void *color_space) {
  (void)color_space;
}

// UIGraphics' image contexts: a stack of CGBitmapContexts. And pictures saved to the photo album.
#include "frameworks.h"

void *CGBitmapContextCreate(void *, size_t, size_t, size_t, size_t, void *, unsigned);
void *CGColorSpaceCreateDeviceRGB(void);
void CGContextRelease(void *);
void *CGBitmapContextCreateImage(void *);
void CGImageRelease(void *);
void CGContextTranslateCTM(void *, CGFloat, CGFloat);
void CGContextScaleCTM(void *, CGFloat, CGFloat);
static void *ctxStack[16];
static CGFloat scaleStack[16];
static int nctx;

void UIGraphicsBeginImageContextWithOptions(CGSize s, BOOL opaque, CGFloat scale) {
  (void)opaque;
  if (nctx >= 16) {
    return;
  }
  if (scale <= 0) {
    scale = 1;
  }
  size_t w = (size_t)(s.width * scale + 0.5f), h = (size_t)(s.height * scale + 0.5f);
  // premultiplied last
  void *c = CGBitmapContextCreate(0, w ? w : 1, h ? h : 1, 8, 0, CGColorSpaceCreateDeviceRGB(), 1);
  // UIKit coordinates: y down
  CGContextTranslateCTM(c, 0, h);
  CGContextScaleCTM(c, scale, -scale);
  scaleStack[nctx] = scale;
  ctxStack[nctx++] = c;
}

void UIGraphicsBeginImageContext(CGSize s) {
  UIGraphicsBeginImageContextWithOptions(s, NO, 1);
}

void *UIGraphicsGetCurrentContext(void) {
  return nctx ? ctxStack[nctx - 1] : 0;
}

id UIGraphicsGetImageFromCurrentImageContext(void) {
  if (!nctx) {
    return nil;
  }
  void *img = CGBitmapContextCreateImage(ctxStack[nctx - 1]);
  id u = [objc_lookUpClass("UIImage") imageWithCGImage:img scale:scaleStack[nctx - 1] orientation:0];
  CGImageRelease(img);
  return u;
}

void UIGraphicsEndImageContext(void) {
  if (nctx) {
    CGContextRelease(ctxStack[--nctx]);
  }
}

// saving to the photo album: the browser offers the PNG as a download
void host_save_image(const void *png, int n);
id fw_cgimage_png(void *img);

void UIImageWriteToSavedPhotosAlbum(id image, id target, SEL done, void *ctx) {
  id png = fw_cgimage_png([image CGImage]);
  if (png) {
    host_save_image([png bytes], (int)[png length]);
  }
  if (target && done) {
    ((void (*)(id, SEL, id, id, void *))objc_msg_lookup(target, done))(
        target, done, image,
        png ? nil
            : [objc_lookUpClass("NSError") errorWithDomain:@"ALAssetsLibraryErrorDomain"
                                                      code:-3301
                                                  userInfo:nil],
        ctx);
  }
}

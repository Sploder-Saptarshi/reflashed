// EAGL: OpenGL ES contexts on the page's one WebGL2 context. ES2 and ES3 are offered (WebGL2 is ES3); ES1 is
// refused, as on hardware without it. The layer's drawable is an ordinary renderbuffer the host sizes to the
// layer; presentRenderbuffer: copies it to the canvas.
#include "frameworks.h"

void host_gl_drawable(int w, int h);  // storage for the bound renderbuffer, now the drawable
void host_gl_present(void);

@interface EAGLSharegroup : NSObject
@end

@implementation EAGLSharegroup
@end

@interface CALayer : NSObject {
@public
  CGRect _bounds;
  CGPoint _position, _anchor;
  CGFloat _scale;
}
@end

@interface EAGLContext : NSObject {
@public
  NSUInteger _api;
  id _share;
  BOOL _mt;
}
@end

static EAGLContext *current;

@implementation EAGLContext

- (id)initWithAPI:(NSUInteger)api {
  return [self initWithAPI:api sharegroup:nil];
}

- (id)initWithAPI:(NSUInteger)api sharegroup:(id)g {
  if (api != 2 && api != 3) {
    [self release];
    return nil;
  }
  if ((self = [super init])) {
    _api = api;
    _share = g ? [g retain] : [[EAGLSharegroup alloc] init];
  }
  return self;
}

- (void)dealloc {
  if (current == self) {
    current = nil;
  }
  [_share release];
  [super dealloc];
}

+ (BOOL)setCurrentContext:(id)c {
  [c retain];
  [current release];
  current = c;
  return YES;
}

+ (id)currentContext {
  return current;
}

- (NSUInteger)API {
  return _api;
}

- (id)sharegroup {
  return _share;
}

- (BOOL)isMultiThreaded {
  return _mt;
}

- (void)setMultiThreaded:(BOOL)b {
  _mt = b;
}

- (BOOL)renderbufferStorage:(NSUInteger)target fromDrawable:(id)layer {
  (void)target;
  CALayer *l = layer;
  CGFloat s = l ? (l->_scale > 0 ? l->_scale : 1) : 1;
  int w = l ? (int)(l->_bounds.size.width * s + 0.5f) : 0,
      h = l ? (int)(l->_bounds.size.height * s + 0.5f) : 0;
  host_gl_drawable(w, h);
  return YES;
}

- (BOOL)presentRenderbuffer:(NSUInteger)target {
  (void)target;
  host_gl_present();
  return YES;
}

- (BOOL)presentRenderbuffer:(NSUInteger)target atTime:(double)t {
  (void)t;
  return [self presentRenderbuffer:target];
}

@end

#pragma once
#include "frameworks.h"

@interface CALayer : NSObject {
@public
  CGRect _bounds;
  CGPoint _position, _anchor;
  CGFloat _scale;
  BOOL _opaque, _hidden;
  id _delegate, _sublayers, _superlayer, _props;
  CGAffineTransform _xform;
}
- (void)setFrame:(CGRect)f;
- (void)setBounds:(CGRect)b;
- (void)setNeedsDisplay;
- (void)addSublayer:(id)layer;
- (void)removeFromSuperlayer;
@end

@interface UIResponder : NSObject
- (BOOL)becomeFirstResponder;
- (BOOL)resignFirstResponder;
@end

@interface UIView : UIResponder {
@public
  CALayer *_layer;
  id _subviews;
  UIView *_superview;
  id _bg;
  NSInteger _tag;
  NSUInteger _autoresize;
  BOOL _hidden, _userInteraction, _multiTouch, _opaqueV, _clips;
  CGAffineTransform _transform;
  id _gestures;
  CGFloat _alpha;
  id _controller;  // the view controller whose view this is (the next responder)
}
- (id)initWithFrame:(CGRect)f;
- (CGRect)frame;
- (CGRect)bounds;
- (void)setFrame:(CGRect)f;
- (id)window;
- (id)superview;
- (void)addSubview:(UIView *)view;
- (void)removeFromSuperview;
- (void)setHidden:(BOOL)hidden;
- (void)layoutSubviews;
- (void)resizeSubviewsFrom:(CGSize)old;
- (void)rescaleTo:(CGFloat)scale;
@end

@interface UIWindow : UIView {
@public
  id _root;
}
- (id)rootViewController;
@end

@interface UIViewController : UIResponder {
@public
  UIView *_view;
  id _presented, _presenting, _nibName;
}
- (id)initWithNibName:(id)name bundle:(id)bundle;
- (id)view;
- (void)loadView;
- (void)viewDidLoad;
@end

@interface UIApplication : UIResponder {
@public
  id _delegate, _windows, _keyWindow;
  BOOL _idle, _sbHidden;
  NSInteger _sbOrient, _badge;
}
@end

extern id fw_app;  // the UIApplication

static inline CGRect fw_rect(CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
  CGRect r = {{x, y}, {w, h}};
  return r;
}

// CSS width, height and devicePixelRatio of the player's element, as of the last fw_screen_update
extern float fw_screen_size[3];
void fw_screen_update(void);

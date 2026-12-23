#include "UIKit.h"

id fw_first_responder;

@implementation UIResponder

- (id)nextResponder {
  return nil;
}

- (BOOL)canBecomeFirstResponder {
  return NO;
}

- (BOOL)becomeFirstResponder {
  if (![self canBecomeFirstResponder]) {
    return NO;
  }
  fw_first_responder = self;
  return YES;
}

- (BOOL)resignFirstResponder {
  if (fw_first_responder == self) {
    fw_first_responder = nil;
  }
  return YES;
}

- (BOOL)isFirstResponder {
  return fw_first_responder == self;
}

- (void)touchesBegan:(id)t withEvent:(id)e {
  (void)t;
  (void)e;
}

- (void)touchesMoved:(id)t withEvent:(id)e {
  (void)t;
  (void)e;
}

- (void)touchesEnded:(id)t withEvent:(id)e {
  (void)t;
  (void)e;
}

- (void)touchesCancelled:(id)t withEvent:(id)e {
  (void)t;
  (void)e;
}

@end

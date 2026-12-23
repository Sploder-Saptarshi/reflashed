// Core Animation's clock and 3D transforms
#include "frameworks.h"

double host_now(void);

double CACurrentMediaTime(void) {
  return host_now() / 1000.0;
}

typedef struct {
  CGFloat m[16];
} CATransform3D;

const CATransform3D CATransform3DIdentity = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};

CATransform3D CATransform3DScale(CATransform3D t, CGFloat sx, CGFloat sy, CGFloat sz) {
  for (int i = 0; i < 4; i++) {
    t.m[i] *= sx;
    t.m[4 + i] *= sy;
    t.m[8 + i] *= sz;
  }
  return t;
}

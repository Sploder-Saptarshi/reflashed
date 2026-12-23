// CoreMotion and CoreLocation, for a computer without sensors.
#include "frameworks.h"

const double kCLLocationAccuracyBestForNavigation = -2, kCLLocationAccuracyBest = -1,
             kCLLocationAccuracyNearestTenMeters = 10, kCLLocationAccuracyHundredMeters = 100,
             kCLLocationAccuracyKilometer = 1000, kCLLocationAccuracyThreeKilometers = 3000;

// CoreMotion: a computer has no motion sensors, so nothing is ever delivered (flash.sensors.Accelerometer
// stays muted)
@interface CMMotionManager : NSObject
@end

@implementation CMMotionManager

- (void)setAccelerometerUpdateInterval:(double)s {
  (void)s;
}

- (void)setDeviceMotionUpdateInterval:(double)s {
  (void)s;
}

- (void)startAccelerometerUpdatesToQueue:(id)q withHandler:(id)h {
  (void)q;
  (void)h;
}

- (void)startDeviceMotionUpdatesToQueue:(id)q withHandler:(id)h {
  (void)q;
  (void)h;
}

- (void)stopAccelerometerUpdates {
}

- (void)stopDeviceMotionUpdates {
}

- (BOOL)isAccelerometerAvailable {
  return NO;
}

- (BOOL)isDeviceMotionAvailable {
  return NO;
}

@end

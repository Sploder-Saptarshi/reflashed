// UIScreen and UIDevice: facts about the page
#include "UIKit.h"

void host_screen(float *size);

@interface UIScreen : NSObject
@end

float fw_screen_size[3];

void fw_screen_update(void) {
  host_screen(fw_screen_size);
  if (fw_screen_size[0] <= 0) {
    fw_screen_size[0] = 1024;
    fw_screen_size[1] = 768;
  }
  if (fw_screen_size[2] <= 0) {
    fw_screen_size[2] = 1;
  }
}

@implementation UIScreen

+ (id)mainScreen {
  static id s;
  if (!s) {
    s = [[self alloc] init];
  }
  return s;
}

+ (id)screens {
  return [NSArray arrayWithObjects:[self mainScreen], nil];
}

- (CGRect)bounds {
  fw_screen_update();
  return fw_rect(0, 0, fw_screen_size[0], fw_screen_size[1]);
}

- (CGRect)nativeBounds {
  fw_screen_update();
  return fw_rect(0, 0, fw_screen_size[0] * fw_screen_size[2], fw_screen_size[1] * fw_screen_size[2]);
}

- (CGRect)applicationFrame {
  return [self bounds];
}

- (CGFloat)scale {
  fw_screen_update();
  return fw_screen_size[2];
}

- (CGFloat)nativeScale {
  return [self scale];
}

- (NSInteger)maximumFramesPerSecond {
  return 60;
}

- (id)currentMode {
  return nil;
}

- (CGFloat)brightness {
  return 1;
}

@end

@interface UIDevice : NSObject {
@public
  NSInteger _orient;
  BOOL _gen;
}
@end

@implementation UIDevice

+ (id)currentDevice {
  static id d;
  if (!d) {
    d = [[self alloc] init];
  }
  return d;
}

- (id)systemVersion {
  return @"12.0";
}

- (id)systemName {
  return @"iOS";
}

- (id)model {
  return @"iPad";
}

- (id)localizedModel {
  return @"iPad";
}

- (id)name {
  return @"Browser";
}

// pad: AIR picks desktop-like defaults
- (NSInteger)userInterfaceIdiom {
  return 1;
}

// landscape
- (NSInteger)orientation {
  return _orient ? _orient : 3;
}

- (void)beginGeneratingDeviceOrientationNotifications {
  _gen = YES;
}

- (void)endGeneratingDeviceOrientationNotifications {
  _gen = NO;
}

- (BOOL)isGeneratingDeviceOrientationNotifications {
  return _gen;
}

- (BOOL)isMultitaskingSupported {
  return YES;
}

- (BOOL)isBatteryMonitoringEnabled {
  return NO;
}

- (void)setBatteryMonitoringEnabled:(BOOL)b {
  (void)b;
}

- (float)batteryLevel {
  return -1;
}

- (NSInteger)batteryState {
  return 0;
}

- (id)identifierForVendor {
  return nil;
}

- (void)setProximityMonitoringEnabled:(BOOL)b {
  (void)b;
}

@end

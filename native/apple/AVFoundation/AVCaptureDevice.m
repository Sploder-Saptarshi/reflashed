// AVCaptureDevice: the player's cameras are platform/media/camera_microphone.c's. The system's
// permission is always there: whether the site may use a device is SettingsManager::IsMuted's question, as in
// Flash Player
#include "frameworks.h"

@interface AVCaptureDevice : NSObject
@end

@implementation AVCaptureDevice

+ (NSInteger)authorizationStatusForMediaType:(id)t {
  (void)t;
  return 3;
}

+ (void)requestAccessForMediaType:(id)t completionHandler:(void (^)(BOOL))b {
  (void)t;
  if (b) {
    b(YES);
  }
}

+ (id)devicesWithMediaType:(id)t {
  (void)t;
  return [NSArray array];
}

+ (id)devices {
  return [NSArray array];
}

+ (id)defaultDeviceWithMediaType:(id)t {
  (void)t;
  return nil;
}

@end

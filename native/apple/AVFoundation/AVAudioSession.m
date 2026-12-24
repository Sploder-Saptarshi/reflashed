// AVAudioSession: one shared session on the built-in speaker; categories and options are recorded.
#include "frameworks.h"

int host_cap_count(int kind);  // 1 cameras, 2 microphones

id const AVAudioSessionCategoryAmbient = @"AVAudioSessionCategoryAmbient",
         AVAudioSessionCategorySoloAmbient = @"AVAudioSessionCategorySoloAmbient",
         AVAudioSessionCategoryPlayback = @"AVAudioSessionCategoryPlayback",
         AVAudioSessionCategoryRecord = @"AVAudioSessionCategoryRecord",
         AVAudioSessionCategoryPlayAndRecord = @"AVAudioSessionCategoryPlayAndRecord",
         AVAudioSessionModeDefault = @"AVAudioSessionModeDefault",
         AVAudioSessionInterruptionNotification = @"AVAudioSessionInterruptionNotification",
         AVAudioSessionRouteChangeNotification = @"AVAudioSessionRouteChangeNotification",
         AVAudioSessionInterruptionTypeKey = @"AVAudioSessionInterruptionTypeKey",
         AVAudioSessionRouteChangeReasonKey = @"AVAudioSessionRouteChangeReasonKey",
         AVAudioSessionPortBuiltInSpeaker = @"Speaker", AVAudioSessionPortHeadphones = @"Headphones",
         AVAudioSessionPortBuiltInReceiver = @"Receiver";

@interface AVAudioSessionPortDescription : NSObject {
@public
  id _type;
}
- (id)portType;
- (id)portName;
@end

@implementation AVAudioSessionPortDescription

- (id)portType {
  return _type;
}

- (id)portName {
  return _type;
}

- (id)UID {
  return _type;
}

@end

@interface AVAudioSessionRouteDescription : NSObject {
@public
  id _outputs;
}
- (id)outputs;
- (id)inputs;
@end

@implementation AVAudioSessionRouteDescription

- (id)outputs {
  return _outputs;
}

// only counted
- (id)inputs {
  return host_cap_count(2) ? _outputs : [NSArray array];
}

@end

@interface AVAudioSession : NSObject {
  id _category, _mode;
  NSUInteger _options;
  id _route;
}
@end

@implementation AVAudioSession

+ (id)sharedInstance {
  static AVAudioSession *s;
  if (!s) {
    s = [[AVAudioSession alloc] init];
    s->_category = AVAudioSessionCategorySoloAmbient;
    s->_mode = AVAudioSessionModeDefault;
    AVAudioSessionPortDescription *p = [[AVAudioSessionPortDescription alloc] init];
    p->_type = AVAudioSessionPortBuiltInSpeaker;
    AVAudioSessionRouteDescription *r = [[AVAudioSessionRouteDescription alloc] init];
    r->_outputs = [[NSArray alloc] initWithObjects:p, nil];
    s->_route = r;
  }
  return s;
}

- (BOOL)setCategory:(id)c error:(id *)e {
  if (e) {
    *e = nil;
  }
  _category = [c retain];
  return YES;
}

- (BOOL)setCategory:(id)c withOptions:(NSUInteger)o error:(id *)e {
  _options = o;
  return [self setCategory:c error:e];
}

- (BOOL)setCategory:(id)c mode:(id)m options:(NSUInteger)o error:(id *)e {
  _mode = [m retain];
  return [self setCategory:c withOptions:o error:e];
}

- (id)category {
  return _category;
}

- (NSUInteger)categoryOptions {
  return _options;
}

- (BOOL)setMode:(id)m error:(id *)e {
  if (e) {
    *e = nil;
  }
  _mode = [m retain];
  return YES;
}

- (id)mode {
  return _mode;
}

- (BOOL)setActive:(BOOL)a error:(id *)e {
  (void)a;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (BOOL)setActive:(BOOL)a withOptions:(NSUInteger)o error:(id *)e {
  (void)o;
  return [self setActive:a error:e];
}

- (id)currentRoute {
  return _route;
}

- (BOOL)overrideOutputAudioPort:(NSUInteger)p error:(id *)e {
  (void)p;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (double)sampleRate {
  return 44100;
}

- (BOOL)setPreferredSampleRate:(double)r error:(id *)e {
  (void)r;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (BOOL)setPreferredIOBufferDuration:(double)d error:(id *)e {
  (void)d;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (double)IOBufferDuration {
  return 0.023;
}

- (NSInteger)outputNumberOfChannels {
  return 2;
}

- (float)outputVolume {
  return 1;
}

- (BOOL)isOtherAudioPlaying {
  return NO;
}

- (BOOL)otherAudioPlaying {
  return NO;
}

- (BOOL)isInputAvailable {
  return host_cap_count(2) != 0;
}

- (BOOL)inputAvailable {
  return host_cap_count(2) != 0;
}

// AVAudioSessionRecordPermissionGranted 'grnt'; muting is SettingsManager's
// (platform/media/capture_permission.c)
- (NSUInteger)recordPermission {
  return 0x67726E74;
}

- (void)requestRecordPermission:(void (^)(BOOL))b {
  if (b) {
    b(YES);
  }
}

@end

// NSProcessInfo
#include "frameworks.h"

@interface NSProcessInfo : NSObject
@end

@implementation NSProcessInfo

+ (id)processInfo {
  static id p;
  if (!p) {
    p = [[self alloc] init];
  }
  return p;
}

- (id)processName {
  return @"AIR";
}

- (int)processIdentifier {
  return 1;
}

- (id)environment {
  return [NSDictionary dictionary];
}

- (id)arguments {
  return [NSArray arrayWithObjects:@"AIR", nil];
}

- (id)hostName {
  return @"localhost";
}

- (id)operatingSystemVersionString {
  return @"Version 12.0";
}

- (unsigned long long)physicalMemory {
  return 2048ull << 20;
}

- (NSUInteger)processorCount {
  return 1;
}

- (NSUInteger)activeProcessorCount {
  return 1;
}

- (double)systemUptime {
  return host_now() / 1000.0;
}

- (id)globallyUniqueString {
  char b[48];
  snprintf(b, sizeof b, "%08X-%04X", (unsigned)host_date(), (unsigned)host_now() & 0xffff);
  return fw_str(b);
}

- (BOOL)isLowPowerModeEnabled {
  return NO;
}

@end

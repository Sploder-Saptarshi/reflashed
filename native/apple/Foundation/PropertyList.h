// Property lists, whose values are NSString, NSNumber, NSData, NSDate, NSArray and NSDictionary
#pragma once
#include "frameworks.h"

// Both forms; nil if it is neither
id fw_plist_parse(const void *bytes, size_t length);
id fw_plist_read_file(id path);
id fw_plist_xml(id value);

BOOL fw_plist_is_binary(const void *bytes, size_t length);
id fw_plist_read_binary(const unsigned char *bytes, size_t length);
id fw_plist_read_xml(const char *text, size_t length);

@interface NSDate : NSObject
+ (id)dateWithTimeIntervalSinceReferenceDate:(double)seconds;
- (double)timeIntervalSinceReferenceDate;
@end

#include "PropertyList.h"

id fw_plist_parse(const void *bytes, size_t length) {
  return fw_plist_is_binary(bytes, length) ? fw_plist_read_binary(bytes, length)
                                           : fw_plist_read_xml(bytes, length);
}

id fw_plist_read_file(id path) {
  id data = [NSData dataWithContentsOfFile:path];
  return data ? fw_plist_parse([data bytes], [data length]) : nil;
}

enum { NSPropertyListMutableContainers = 1, NSPropertyListMutableContainersAndLeaves = 2 };

enum { NSPropertyListXMLFormat_v1_0 = 100, NSPropertyListBinaryFormat_v1_0 = 200 };

@interface NSPropertyListSerialization : NSObject
@end

@implementation NSPropertyListSerialization

+ (id)propertyListWithData:(id)d options:(NSUInteger)o format:(NSUInteger *)f error:(id *)e {
  if (e) {
    *e = nil;
  }
  id r = fw_plist_parse([d bytes], [d length]);
  if (f) {
    *f = fw_plist_is_binary([d bytes], [d length]) ? NSPropertyListBinaryFormat_v1_0
                                                   : NSPropertyListXMLFormat_v1_0;
  }
  return o & (NSPropertyListMutableContainers | NSPropertyListMutableContainersAndLeaves)
             ? [[r mutableCopy] autorelease]
             : r;
}

+ (id)propertyListFromData:(id)d
          mutabilityOption:(NSUInteger)o
                    format:(NSUInteger *)f
          errorDescription:(id *)e {
  return [self propertyListWithData:d options:o format:f error:e];
}

+ (id)dataWithPropertyList:(id)p format:(NSUInteger)f options:(NSUInteger)o error:(id *)e {
  (void)f;
  (void)o;
  if (e) {
    *e = nil;
  }
  return [fw_plist_xml(p) dataUsingEncoding:4];
}

+ (id)dataFromPropertyList:(id)p format:(NSUInteger)f errorDescription:(id *)e {
  return [self dataWithPropertyList:p format:f options:0 error:e];
}

+ (BOOL)propertyList:(id)p isValidForFormat:(NSUInteger)f {
  (void)p;
  (void)f;
  return YES;
}

@end

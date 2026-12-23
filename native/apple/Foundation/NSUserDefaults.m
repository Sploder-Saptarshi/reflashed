// NSUserDefaults (kept in a plist in the documents directory)
#include "PropertyList.h"

const char *fw_documents_path(void);

@interface NSUserDefaults : NSObject {
@public
  id _values;
}
@end

static id defaults_path(void) {
  return
      [[NSString stringWithUTF8String:fw_documents_path()] stringByAppendingPathComponent:@".defaults.plist"];
}

@implementation NSUserDefaults

+ (id)standardUserDefaults {
  static NSUserDefaults *defaults;
  if (!defaults) {
    defaults = [[self alloc] init];
    id kept = fw_plist_read_file(defaults_path());
    defaults->_values = kept ? [kept mutableCopy] : [[NSMutableDictionary alloc] init];
  }
  return defaults;
}

- (id)objectForKey:(id)key {
  return [_values objectForKey:key];
}

- (void)setObject:(id)value forKey:(id)key {
  if (value) {
    [_values setObject:value forKey:key];
  } else {
    [_values removeObjectForKey:key];
  }
}

- (void)removeObjectForKey:(id)key {
  [_values removeObjectForKey:key];
}

- (id)stringForKey:(id)key {
  id value = [_values objectForKey:key];
  return [value isKindOfClass:objc_lookUpClass("NSString")]   ? value
         : [value isKindOfClass:objc_lookUpClass("NSNumber")] ? [value stringValue]
                                                              : nil;
}

- (id)arrayForKey:(id)key {
  id value = [_values objectForKey:key];
  return [value isKindOfClass:objc_lookUpClass("NSArray")] ? value : nil;
}

- (id)dictionaryForKey:(id)key {
  id value = [_values objectForKey:key];
  return [value isKindOfClass:objc_lookUpClass("NSDictionary")] ? value : nil;
}

- (id)dataForKey:(id)key {
  id value = [_values objectForKey:key];
  return [value isKindOfClass:objc_lookUpClass("NSData")] ? value : nil;
}

- (BOOL)boolForKey:(id)key {
  return [[_values objectForKey:key] boolValue];
}

- (NSInteger)integerForKey:(id)key {
  return [[_values objectForKey:key] intValue];
}

- (float)floatForKey:(id)key {
  return [[_values objectForKey:key] floatValue];
}

- (double)doubleForKey:(id)key {
  return [[_values objectForKey:key] doubleValue];
}

- (void)setBool:(BOOL)value forKey:(id)key {
  [self setObject:[NSNumber numberWithBool:value] forKey:key];
}

- (void)setInteger:(NSInteger)value forKey:(id)key {
  [self setObject:[NSNumber numberWithInt:value] forKey:key];
}

- (void)setFloat:(float)value forKey:(id)key {
  [self setObject:[NSNumber numberWithFloat:value] forKey:key];
}

- (void)setDouble:(double)value forKey:(id)key {
  [self setObject:[NSNumber numberWithDouble:value] forKey:key];
}

- (void)registerDefaults:(id)defaults {
  for (id key in defaults) {
    if (![_values objectForKey:key]) {
      [_values setObject:[defaults objectForKey:key] forKey:key];
    }
  }
}

- (BOOL)synchronize {
  return [_values writeToFile:defaults_path() atomically:YES];
}

- (id)dictionaryRepresentation {
  return [[_values copy] autorelease];
}

@end

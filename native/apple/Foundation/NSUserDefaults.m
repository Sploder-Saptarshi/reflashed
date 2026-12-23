// NSUserDefaults (kept in a plist in the documents directory)
#include "frameworks.h"

const char *fw_documents_path(void);

@interface NSUserDefaults : NSObject {
@public
  id _d;
}
@end

@implementation NSUserDefaults

+ (id)standardUserDefaults {
  static NSUserDefaults *u;
  if (!u) {
    u = [[self alloc] init];
    extern id fw_plist_read_file(id);
    id d = fw_plist_read_file([[NSString stringWithUTF8String:fw_documents_path()]
        stringByAppendingPathComponent:@".defaults.plist"]);
    u->_d = d ? [d mutableCopy] : [[NSMutableDictionary alloc] init];
  }
  return u;
}

- (id)objectForKey:(id)k {
  return [_d objectForKey:k];
}

- (void)setObject:(id)o forKey:(id)k {
  if (o) {
    [_d setObject:o forKey:k];
  } else {
    [_d removeObjectForKey:k];
  }
}

- (void)removeObjectForKey:(id)k {
  [_d removeObjectForKey:k];
}

- (id)stringForKey:(id)k {
  id o = [_d objectForKey:k];
  return [o isKindOfClass:objc_lookUpClass("NSString")]   ? o
         : [o isKindOfClass:objc_lookUpClass("NSNumber")] ? [o stringValue]
                                                          : nil;
}

- (id)arrayForKey:(id)k {
  id o = [_d objectForKey:k];
  return [o isKindOfClass:objc_lookUpClass("NSArray")] ? o : nil;
}

- (id)dictionaryForKey:(id)k {
  id o = [_d objectForKey:k];
  return [o isKindOfClass:objc_lookUpClass("NSDictionary")] ? o : nil;
}

- (id)dataForKey:(id)k {
  id o = [_d objectForKey:k];
  return [o isKindOfClass:objc_lookUpClass("NSData")] ? o : nil;
}

- (BOOL)boolForKey:(id)k {
  return [[_d objectForKey:k] boolValue];
}

- (NSInteger)integerForKey:(id)k {
  return [[_d objectForKey:k] intValue];
}

- (float)floatForKey:(id)k {
  return [[_d objectForKey:k] floatValue];
}

- (double)doubleForKey:(id)k {
  return [[_d objectForKey:k] doubleValue];
}

- (void)setBool:(BOOL)v forKey:(id)k {
  [self setObject:[NSNumber numberWithBool:v] forKey:k];
}

- (void)setInteger:(NSInteger)v forKey:(id)k {
  [self setObject:[NSNumber numberWithInt:v] forKey:k];
}

- (void)setFloat:(float)v forKey:(id)k {
  [self setObject:[NSNumber numberWithFloat:v] forKey:k];
}

- (void)setDouble:(double)v forKey:(id)k {
  [self setObject:[NSNumber numberWithDouble:v] forKey:k];
}

- (void)registerDefaults:(id)d {
  for (id k in d) {
    if (![_d objectForKey:k]) {
      [_d setObject:[d objectForKey:k] forKey:k];
    }
  }
}

- (BOOL)synchronize {
  return [_d writeToFile:[[NSString stringWithUTF8String:fw_documents_path()]
                             stringByAppendingPathComponent:@".defaults.plist"]
              atomically:YES];
}

- (id)dictionaryRepresentation {
  return [[_d copy] autorelease];
}

@end

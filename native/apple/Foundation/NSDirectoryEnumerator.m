// NSDirectoryEnumerator: what NSFileManager's enumeratorAtPath: gives. All that is in a folder and in the
// folders in it, as paths relative to the folder
#include "frameworks.h"

@interface NSFileManager : NSObject
+ (id)defaultManager;
- (BOOL)fileExistsAtPath:(id)path isDirectory:(BOOL *)directory;
- (id)contentsOfDirectoryAtPath:(id)path error:(id *)error;
- (id)attributesOfItemAtPath:(id)path error:(id *)error;
@end

@interface NSDirectoryEnumerator : NSObject {
  id _base, _waiting;  // _waiting: the paths still to come
  id _current;
}
@end

@implementation NSDirectoryEnumerator

- (id)initWithPath:(id)path {
  if ((self = [super init])) {
    _base = [path copy];
    _waiting = [[NSMutableArray alloc] init];
    for (id name in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:path error:0]) {
      [_waiting addObject:name];
    }
  }
  return self;
}

- (void)dealloc {
  [_waiting release];
  [_base release];
  [_current release];
  [super dealloc];
}

- (id)nextObject {
  if (![_waiting count]) {
    return nil;
  }
  id path = [[[_waiting objectAtIndex:0] retain] autorelease];
  [_waiting removeObjectAtIndex:0];
  [_current release];
  _current = [path retain];
  id full = [_base stringByAppendingPathComponent:path];
  BOOL is_directory = NO;
  if ([[NSFileManager defaultManager] fileExistsAtPath:full isDirectory:&is_directory] && is_directory) {
    for (id name in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:full error:0]) {
      [_waiting addObject:[path stringByAppendingPathComponent:name]];
    }
  }
  return path;
}

- (void)skipDescendents {
  id prefix = [_current stringByAppendingString:@"/"];
  NSUInteger i = 0;
  while (i < [_waiting count]) {
    if ([[_waiting objectAtIndex:i] hasPrefix:prefix]) {
      [_waiting removeObjectAtIndex:i];
    } else {
      i++;
    }
  }
}

- (void)skipDescendants {
  [self skipDescendents];
}

- (id)fileAttributes {
  return
      [[NSFileManager defaultManager] attributesOfItemAtPath:[_base stringByAppendingPathComponent:_current]
                                                       error:0];
}

- (id)allObjects {
  id all = [NSMutableArray array];
  id path;
  while ((path = [self nextObject])) {
    [all addObject:path];
  }
  return all;
}

@end

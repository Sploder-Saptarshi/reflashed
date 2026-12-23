// NSString: strings that are paths
#include "NSString.h"

@implementation NSString (Paths)

- (id)pathComponents {
  id arr = [objc_lookUpClass("NSMutableArray") array];
  if ([self hasPrefix:@"/"]) {
    [arr addObject:@"/"];
  }
  for (id c in [self componentsSeparatedByString:@"/"]) {
    if ([c length]) {
      [arr addObject:c];
    }
  }
  return arr;
}

- (id)lastPathComponent {
  NSUInteger n = [self length];
  while (n > 1 && [self characterAtIndex:n - 1] == '/') {
    n--;
  }
  id s = [self substringToIndex:n];
  NSRange r = [s rangeOfString:@"/" options:NSBackwardsSearch];
  return (r.location == NSNotFound || n == 1) ? s : [s substringFromIndex:r.location + 1];
}

- (id)stringByDeletingLastPathComponent {
  NSUInteger n = [self length];
  while (n > 1 && [self characterAtIndex:n - 1] == '/') {
    n--;
  }
  id s = [self substringToIndex:n];
  NSRange r = [s rangeOfString:@"/" options:NSBackwardsSearch];
  if (r.location == NSNotFound) {
    return @"";
  }
  if (r.location == 0) {
    return @"/";
  }
  return [s substringToIndex:r.location];
}

- (id)stringByAppendingPathComponent:(id)c {
  NSUInteger n = [self length];
  if (!n) {
    return [[c copy] autorelease];
  }
  if ([self characterAtIndex:n - 1] == '/') {
    return [self stringByAppendingString:[c hasPrefix:@"/"] ? [c substringFromIndex:1] : c];
  }
  return [self stringByAppendingString:[c hasPrefix:@"/"] ? c : [@"/" stringByAppendingString:c]];
}

- (id)pathExtension {
  id l = [self lastPathComponent];
  NSRange r = [l rangeOfString:@"." options:NSBackwardsSearch];
  return (r.location == NSNotFound || r.location == 0) ? @"" : [l substringFromIndex:r.location + 1];
}

- (id)stringByDeletingPathExtension {
  id l = [self lastPathComponent];
  NSRange r = [l rangeOfString:@"." options:NSBackwardsSearch];
  if (r.location == NSNotFound || r.location == 0) {
    return self;
  }
  return [self substringToIndex:[self length] - ([l length] - r.location)];
}

- (id)stringByAppendingPathExtension:(id)e {
  return [[self stringByAppendingString:@"."] stringByAppendingString:e];
}

- (BOOL)isAbsolutePath {
  return [self hasPrefix:@"/"] || [self hasPrefix:@"~"];
}

- (id)stringByExpandingTildeInPath {
  return [self hasPrefix:@"~"] ? [@"/home" stringByAppendingString:[self substringFromIndex:1]] : self;
}

- (id)stringByStandardizingPath {
  id comps = [self pathComponents];
  id out = [objc_lookUpClass("NSMutableArray") array];
  for (id c in comps) {
    if ([c isEqualToString:@"."]) {
      continue;
    }
    if ([c isEqualToString:@".."] && [out count] && ![[out lastObject] isEqualToString:@"/"]) {
      [out removeLastObject];
      continue;
    }
    [out addObject:c];
  }
  NSStringImpl *r = [[NSStringImpl alloc] init];
  for (NSUInteger i = 0; i < [out count]; i++) {
    id c = [out objectAtIndex:i];
    if (i && !(i == 1 && [[out objectAtIndex:0] isEqualToString:@"/"])) {
      [r appendString:@"/"];
    }
    [r appendString:c];
  }
  return [r autorelease];
}

- (id)stringByResolvingSymlinksInPath {
  return [self stringByStandardizingPath];
}

@end

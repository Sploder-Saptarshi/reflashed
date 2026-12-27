// NSString: strings that are paths
#include "NSString.h"

static id withoutTrailingSlashes(id s) {
  NSUInteger n = [s length];
  while (n > 1 && [s characterAtIndex:n - 1] == '/') {
    n--;
  }
  return [s substringToIndex:n];
}

// Where the extension of a file's name starts; a leading dot starts none
static NSUInteger extensionDot(id name) {
  NSRange r = [name rangeOfString:@"." options:NSBackwardsSearch];
  return r.location == 0 ? NSNotFound : r.location;
}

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
  id s = withoutTrailingSlashes(self);
  NSRange r = [s rangeOfString:@"/" options:NSBackwardsSearch];
  return (r.location == NSNotFound || [s length] == 1) ? s : [s substringFromIndex:r.location + 1];
}

- (id)stringByDeletingLastPathComponent {
  id s = withoutTrailingSlashes(self);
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
  NSUInteger dot = extensionDot(l);
  return dot == NSNotFound ? @"" : [l substringFromIndex:dot + 1];
}

- (id)stringByDeletingPathExtension {
  id l = [self lastPathComponent];
  NSUInteger dot = extensionDot(l);
  return dot == NSNotFound ? self : [self substringToIndex:[self length] - ([l length] - dot)];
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

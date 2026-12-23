// NSBundle: the app bundle lives in the virtual file system at fw_bundle_path()
#include "frameworks.h"

int fw_vfs_stat(const char *path, int *isdir, long *size);
const char *fw_bundle_path(void);

@interface NSBundle : NSObject {
@public
  id _path, _info;
}
@end

@implementation NSBundle

+ (id)mainBundle {
  static NSBundle *b;
  if (!b) {
    b = [[self alloc] init];
    b->_path = [[NSString alloc] initWithUTF8String:fw_bundle_path()];
    extern id fw_plist_read_file(id);
    b->_info = [fw_plist_read_file([b->_path stringByAppendingPathComponent:@"Info.plist"]) retain];
    if (!b->_info) {
      b->_info = [[NSMutableDictionary alloc] init];
    }
  }
  return b;
}

+ (id)bundleForClass:(Class)c {
  (void)c;
  return [self mainBundle];
}

+ (id)bundleWithPath:(id)p {
  NSBundle *b = [[[self alloc] init] autorelease];
  b->_path = [p copy];
  return b;
}

+ (id)bundleWithIdentifier:(id)i {
  (void)i;
  return nil;
}

- (id)bundlePath {
  return _path;
}

- (id)resourcePath {
  return _path;
}

- (id)executablePath {
  return [_path stringByAppendingPathComponent:@"app"];
}

- (id)bundleIdentifier {
  return [_info objectForKey:@"CFBundleIdentifier"];
}

- (id)infoDictionary {
  return _info;
}

- (id)objectForInfoDictionaryKey:(id)k {
  return [_info objectForKey:k];
}

- (id)pathForResource:(id)name ofType:(id)ext inDirectory:(id)dir {
  id p = dir ? [_path stringByAppendingPathComponent:dir] : _path;
  id f = ext && [ext length] ? [name stringByAppendingPathExtension:ext] : name;
  p = [p stringByAppendingPathComponent:f];
  int isdir;
  long sz;
  return fw_vfs_stat(fw_utf8(p), &isdir, &sz) == 0 ? p : nil;
}

- (id)pathForResource:(id)name ofType:(id)ext {
  return [self pathForResource:name ofType:ext inDirectory:nil];
}

- (id)URLForResource:(id)name withExtension:(id)ext {
  id p = [self pathForResource:name ofType:ext];
  return p ? [objc_lookUpClass("NSURL") fileURLWithPath:p] : nil;
}

- (id)localizedStringForKey:(id)k value:(id)v table:(id)t {
  (void)t;
  return v && [v length] ? v : k;
}

- (id)preferredLocalizations {
  return [NSArray arrayWithObjects:@"en", nil];
}

- (BOOL)load {
  return YES;
}

@end

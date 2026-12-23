// NSFileManager over the virtual file system (platform/system/file_system.c)
#include "frameworks.h"

@interface NSURL : NSObject
+ (id)fileURLWithPath:(id)path;
@end

int fw_vfs_stat(const char *path, int *isdir, long *size);
int fw_vfs_mkdir(const char *path);
int fw_vfs_unlink(const char *path);
int fw_vfs_rename(const char *from, const char *to);
int fw_vfs_list(const char *dir, char *out, int n);  // names separated by \n
const char *fw_bundle_path(void);
const char *fw_documents_path(void);

@interface NSFileManager : NSObject
@end

@interface FWDirEnum : NSObject {
@public
  id _stack, _base;
  id _cur;
}
@end

@implementation NSFileManager

+ (id)defaultManager {
  static id m;
  if (!m) {
    m = [[self alloc] init];
  }
  return m;
}

- (BOOL)fileExistsAtPath:(id)p isDirectory:(BOOL *)d {
  int isd = 0;
  long s;
  BOOL r = fw_vfs_stat(fw_utf8(p), &isd, &s) == 0;
  if (d) {
    *d = isd;
  }
  return r;
}

- (BOOL)fileExistsAtPath:(id)p {
  return [self fileExistsAtPath:p isDirectory:0];
}

- (BOOL)isReadableFileAtPath:(id)p {
  return [self fileExistsAtPath:p];
}

- (BOOL)isWritableFileAtPath:(id)p {
  return ![p hasPrefix:[NSString stringWithUTF8String:fw_bundle_path()]];
}

- (BOOL)isExecutableFileAtPath:(id)p {
  (void)p;
  return NO;
}

- (BOOL)isDeletableFileAtPath:(id)p {
  return [self isWritableFileAtPath:p];
}

- (BOOL)createDirectoryAtPath:(id)p withIntermediateDirectories:(BOOL)i attributes:(id)a error:(id *)e {
  (void)a;
  if (e) {
    *e = nil;
  }
  if (i) {
    id acc = @"";
    for (id c in [p pathComponents]) {
      acc = [acc stringByAppendingPathComponent:c];
      if (![self fileExistsAtPath:acc]) {
        fw_vfs_mkdir(fw_utf8(acc));
      }
    }
    return YES;
  }
  return fw_vfs_mkdir(fw_utf8(p)) == 0;
}

- (BOOL)createFileAtPath:(id)p contents:(id)d attributes:(id)a {
  (void)a;
  return [d ? d : [NSData data] writeToFile:p atomically:YES];
}

- (BOOL)removeItemAtPath:(id)p error:(id *)e {
  if (e) {
    *e = nil;
  }
  BOOL d = NO;
  if (![self fileExistsAtPath:p isDirectory:&d]) {
    return NO;
  }
  if (d) {
    for (id c in [self contentsOfDirectoryAtPath:p error:0]) {
      [self removeItemAtPath:[p stringByAppendingPathComponent:c] error:0];
    }
  }
  return fw_vfs_unlink(fw_utf8(p)) == 0;
}

- (BOOL)removeItemAtURL:(id)u error:(id *)e {
  return [self removeItemAtPath:[u path] error:e];
}

- (BOOL)moveItemAtPath:(id)a toPath:(id)b error:(id *)e {
  if (e) {
    *e = nil;
  }
  return fw_vfs_rename(fw_utf8(a), fw_utf8(b)) == 0;
}

- (BOOL)copyItemAtPath:(id)a toPath:(id)b error:(id *)e {
  if (e) {
    *e = nil;
  }
  BOOL d = NO;
  if (![self fileExistsAtPath:a isDirectory:&d]) {
    return NO;
  }
  if (!d) {
    return [[NSData dataWithContentsOfFile:a] writeToFile:b atomically:YES];
  }
  [self createDirectoryAtPath:b withIntermediateDirectories:YES attributes:nil error:0];
  for (id c in [self contentsOfDirectoryAtPath:a error:0]) {
    [self copyItemAtPath:[a stringByAppendingPathComponent:c]
                  toPath:[b stringByAppendingPathComponent:c]
                   error:0];
  }
  return YES;
}

- (id)contentsOfDirectoryAtPath:(id)p error:(id *)e {
  if (e) {
    *e = nil;
  }
  int n = fw_vfs_list(fw_utf8(p), 0, 0);
  if (n < 0) {
    return nil;
  }
  char *b = malloc(n + 1);
  fw_vfs_list(fw_utf8(p), b, n + 1);
  id r = [fw_str(b) componentsSeparatedByString:@"\n"];
  free(b);
  id out = [NSMutableArray array];
  for (id s in r) {
    if ([s length]) {
      [out addObject:s];
    }
  }
  return out;
}

- (id)enumeratorAtPath:(id)p {
  FWDirEnum *en = [[FWDirEnum alloc] init];
  en->_base = [p copy];
  en->_stack = [[NSMutableArray alloc] init];
  for (id c in [self contentsOfDirectoryAtPath:p error:0]) {
    [en->_stack addObject:c];
  }
  return [en autorelease];
}

- (id)attributesOfItemAtPath:(id)p error:(id *)e {
  extern int fw_vfs_times(const char *, double *, double *);
  int d;
  long s;
  double mt, ct;
  if (fw_vfs_stat(fw_utf8(p), &d, &s) || fw_vfs_times(fw_utf8(p), &mt, &ct)) {
    if (e) {
      *e = [objc_lookUpClass("NSError") errorWithDomain:@"NSCocoaErrorDomain" code:260 userInfo:nil];
    }
    return nil;
  }
  if (e) {
    *e = nil;
  }
  Class D = objc_lookUpClass("NSDate");
  return [NSDictionary
      dictionaryWithObjectsAndKeys:[NSNumber numberWithLongLong:s], @"NSFileSize",
                                   d ? @"NSFileTypeDirectory" : @"NSFileTypeRegular", @"NSFileType",
                                   [D dateWithTimeIntervalSince1970:mt / 1000], @"NSFileModificationDate",
                                   [D dateWithTimeIntervalSince1970:ct / 1000], @"NSFileCreationDate",
                                   [NSNumber numberWithInt:d ? 0755 : 0644], @"NSFilePosixPermissions",
                                   [NSNumber numberWithInt:501], @"NSFileOwnerAccountID", @"mobile",
                                   @"NSFileOwnerAccountName", [NSNumber numberWithInt:501],
                                   @"NSFileGroupOwnerAccountID", @"mobile", @"NSFileGroupOwnerAccountName",
                                   nil];
}

- (id)attributesOfFileSystemForPath:(id)p error:(id *)e {
  (void)p;
  if (e) {
    *e = nil;
  }
  return [NSDictionary
      dictionaryWithObjectsAndKeys:[NSNumber numberWithLongLong:1ll << 32], @"NSFileSystemSize",
                                   [NSNumber numberWithLongLong:1ll << 31], @"NSFileSystemFreeSize", nil];
}

- (BOOL)setAttributes:(id)a ofItemAtPath:(id)p error:(id *)e {
  (void)a;
  (void)p;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (BOOL)createSymbolicLinkAtPath:(id)p withDestinationPath:(id)d error:(id *)e {
  return [self copyItemAtPath:d toPath:p error:e];
}

- (id)destinationOfSymbolicLinkAtPath:(id)p error:(id *)e {
  (void)p;
  if (e) {
    *e = nil;
  }
  return nil;
}

- (id)currentDirectoryPath {
  return [NSString stringWithUTF8String:fw_documents_path()];
}

- (BOOL)changeCurrentDirectoryPath:(id)p {
  (void)p;
  return YES;
}

- (id)URLsForDirectory:(NSUInteger)d inDomains:(NSUInteger)m {
  extern id NSSearchPathForDirectoriesInDomains(NSUInteger, NSUInteger, BOOL);
  id out = [NSMutableArray array];
  for (id p in NSSearchPathForDirectoriesInDomains(d, m, YES)) {
    [out addObject:[NSURL fileURLWithPath:p]];
  }
  return out;
}

- (const char *)fileSystemRepresentationWithPath:(id)p {
  return [p UTF8String];
}

- (id)stringWithFileSystemRepresentation:(const char *)s length:(NSUInteger)n {
  return [NSString stringWithFileSystemRepresentation:s length:n];
}

- (id)displayNameAtPath:(id)p {
  return [p lastPathComponent];
}

- (id)contentsAtPath:(id)p {
  return [NSData dataWithContentsOfFile:p];
}

@end

@implementation FWDirEnum

- (void)dealloc {
  [_stack release];
  [_base release];
  [_cur release];
  [super dealloc];
}

- (id)nextObject {
  if (![_stack count]) {
    return nil;
  }
  id rel = [[[_stack objectAtIndex:0] retain] autorelease];
  [_stack removeObjectAtIndex:0];
  [_cur release];
  _cur = [rel retain];
  id full = [_base stringByAppendingPathComponent:rel];
  BOOL d = NO;
  if ([[NSFileManager defaultManager] fileExistsAtPath:full isDirectory:&d] && d) {
    for (id c in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:full error:0]) {
      [_stack addObject:[rel stringByAppendingPathComponent:c]];
    }
  }
  return rel;
}

- (void)skipDescendents {
  id prefix = [_cur stringByAppendingString:@"/"];
  NSUInteger i = 0;
  while (i < [_stack count]) {
    if ([[_stack objectAtIndex:i] hasPrefix:prefix]) {
      [_stack removeObjectAtIndex:i];
    } else {
      i++;
    }
  }
}

- (void)skipDescendants {
  [self skipDescendents];
}

- (id)fileAttributes {
  return [[NSFileManager defaultManager] attributesOfItemAtPath:[_base stringByAppendingPathComponent:_cur]
                                                          error:0];
}

- (id)allObjects {
  id a = [NSMutableArray array];
  id o;
  while ((o = [self nextObject])) {
    [a addObject:o];
  }
  return a;
}

@end

// file attribute dictionaries
@implementation NSDictionary (NSFileAttributes)

- (id)fileType {
  return [self objectForKey:@"NSFileType"];
}

- (unsigned long long)fileSize {
  return [[self objectForKey:@"NSFileSize"] unsignedLongLongValue];
}

- (id)fileModificationDate {
  return [self objectForKey:@"NSFileModificationDate"];
}

- (id)fileCreationDate {
  return [self objectForKey:@"NSFileCreationDate"];
}

- (NSUInteger)filePosixPermissions {
  return [[self objectForKey:@"NSFilePosixPermissions"] unsignedIntValue];
}

- (id)fileOwnerAccountName {
  return [self objectForKey:@"NSFileOwnerAccountName"];
}

@end

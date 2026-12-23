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
int fw_vfs_times(const char *path, double *modified, double *created);
id NSSearchPathForDirectoriesInDomains(NSUInteger directory, NSUInteger domains, BOOL expandTilde);

@interface NSDirectoryEnumerator : NSObject
- (id)initWithPath:(id)path;
@end

@interface NSFileManager : NSObject
@end

static void clear_error(id *error) {
  if (error) {
    *error = nil;
  }
}

@implementation NSFileManager

+ (id)defaultManager {
  static id manager;
  if (!manager) {
    manager = [[self alloc] init];
  }
  return manager;
}

- (BOOL)fileExistsAtPath:(id)path isDirectory:(BOOL *)directory {
  int is_directory = 0;
  long size;
  BOOL exists = fw_vfs_stat(fw_utf8(path), &is_directory, &size) == 0;
  if (directory) {
    *directory = is_directory;
  }
  return exists;
}

- (BOOL)fileExistsAtPath:(id)path {
  return [self fileExistsAtPath:path isDirectory:0];
}

- (BOOL)isReadableFileAtPath:(id)path {
  return [self fileExistsAtPath:path];
}

- (BOOL)isWritableFileAtPath:(id)path {
  return ![path hasPrefix:[NSString stringWithUTF8String:fw_bundle_path()]];
}

- (BOOL)isExecutableFileAtPath:(id)path {
  (void)path;
  return NO;
}

- (BOOL)isDeletableFileAtPath:(id)path {
  return [self isWritableFileAtPath:path];
}

- (BOOL)createDirectoryAtPath:(id)path
    withIntermediateDirectories:(BOOL)with_parents
                     attributes:(id)attributes
                          error:(id *)error {
  (void)attributes;
  clear_error(error);
  if (with_parents) {
    id parent = @"";
    for (id part in [path pathComponents]) {
      parent = [parent stringByAppendingPathComponent:part];
      if (![self fileExistsAtPath:parent]) {
        fw_vfs_mkdir(fw_utf8(parent));
      }
    }
    return YES;
  }
  return fw_vfs_mkdir(fw_utf8(path)) == 0;
}

- (BOOL)createFileAtPath:(id)path contents:(id)data attributes:(id)attributes {
  (void)attributes;
  return [data ? data : [NSData data] writeToFile:path atomically:YES];
}

- (BOOL)removeItemAtPath:(id)path error:(id *)error {
  clear_error(error);
  BOOL is_directory = NO;
  if (![self fileExistsAtPath:path isDirectory:&is_directory]) {
    return NO;
  }
  if (is_directory) {
    for (id name in [self contentsOfDirectoryAtPath:path error:0]) {
      [self removeItemAtPath:[path stringByAppendingPathComponent:name] error:0];
    }
  }
  return fw_vfs_unlink(fw_utf8(path)) == 0;
}

- (BOOL)removeItemAtURL:(id)url error:(id *)error {
  return [self removeItemAtPath:[url path] error:error];
}

- (BOOL)moveItemAtPath:(id)from toPath:(id)to error:(id *)error {
  clear_error(error);
  return fw_vfs_rename(fw_utf8(from), fw_utf8(to)) == 0;
}

- (BOOL)copyItemAtPath:(id)from toPath:(id)to error:(id *)error {
  clear_error(error);
  BOOL is_directory = NO;
  if (![self fileExistsAtPath:from isDirectory:&is_directory]) {
    return NO;
  }
  if (!is_directory) {
    return [[NSData dataWithContentsOfFile:from] writeToFile:to atomically:YES];
  }
  [self createDirectoryAtPath:to withIntermediateDirectories:YES attributes:nil error:0];
  for (id name in [self contentsOfDirectoryAtPath:from error:0]) {
    [self copyItemAtPath:[from stringByAppendingPathComponent:name]
                  toPath:[to stringByAppendingPathComponent:name]
                   error:0];
  }
  return YES;
}

- (id)contentsOfDirectoryAtPath:(id)path error:(id *)error {
  clear_error(error);
  int length = fw_vfs_list(fw_utf8(path), 0, 0);
  if (length < 0) {
    return nil;
  }
  char *lines = malloc(length + 1);
  fw_vfs_list(fw_utf8(path), lines, length + 1);
  id names = [NSMutableArray array];
  for (id name in [fw_str(lines) componentsSeparatedByString:@"\n"]) {
    if ([name length]) {
      [names addObject:name];
    }
  }
  free(lines);
  return names;
}

- (id)enumeratorAtPath:(id)path {
  return [[[NSDirectoryEnumerator alloc] initWithPath:path] autorelease];
}

- (id)attributesOfItemAtPath:(id)path error:(id *)error {
  int is_directory;
  long size;
  double modified, created;  // in milliseconds
  if (fw_vfs_stat(fw_utf8(path), &is_directory, &size) || fw_vfs_times(fw_utf8(path), &modified, &created)) {
    if (error) {
      *error = [objc_lookUpClass("NSError") errorWithDomain:@"NSCocoaErrorDomain" code:260 userInfo:nil];
    }
    return nil;
  }
  clear_error(error);
  Class date = objc_lookUpClass("NSDate");
  return [NSDictionary
      dictionaryWithObjectsAndKeys:[NSNumber numberWithLongLong:size], @"NSFileSize",
                                   is_directory ? @"NSFileTypeDirectory" : @"NSFileTypeRegular",
                                   @"NSFileType", [date dateWithTimeIntervalSince1970:modified / 1000],
                                   @"NSFileModificationDate",
                                   [date dateWithTimeIntervalSince1970:created / 1000], @"NSFileCreationDate",
                                   [NSNumber numberWithInt:is_directory ? 0755 : 0644],
                                   @"NSFilePosixPermissions", [NSNumber numberWithInt:501],
                                   @"NSFileOwnerAccountID", @"mobile", @"NSFileOwnerAccountName",
                                   [NSNumber numberWithInt:501], @"NSFileGroupOwnerAccountID", @"mobile",
                                   @"NSFileGroupOwnerAccountName", nil];
}

- (id)attributesOfFileSystemForPath:(id)path error:(id *)error {
  (void)path;
  clear_error(error);
  return [NSDictionary
      dictionaryWithObjectsAndKeys:[NSNumber numberWithLongLong:1ll << 32], @"NSFileSystemSize",
                                   [NSNumber numberWithLongLong:1ll << 31], @"NSFileSystemFreeSize", nil];
}

- (BOOL)setAttributes:(id)attributes ofItemAtPath:(id)path error:(id *)error {
  (void)attributes;
  (void)path;
  clear_error(error);
  return YES;
}

- (BOOL)createSymbolicLinkAtPath:(id)path withDestinationPath:(id)target error:(id *)error {
  return [self copyItemAtPath:target toPath:path error:error];
}

- (id)destinationOfSymbolicLinkAtPath:(id)path error:(id *)error {
  (void)path;
  clear_error(error);
  return nil;
}

- (id)currentDirectoryPath {
  return [NSString stringWithUTF8String:fw_documents_path()];
}

- (BOOL)changeCurrentDirectoryPath:(id)path {
  (void)path;
  return YES;
}

- (id)URLsForDirectory:(NSUInteger)directory inDomains:(NSUInteger)domains {
  id urls = [NSMutableArray array];
  for (id path in NSSearchPathForDirectoriesInDomains(directory, domains, YES)) {
    [urls addObject:[NSURL fileURLWithPath:path]];
  }
  return urls;
}

- (const char *)fileSystemRepresentationWithPath:(id)path {
  return [path UTF8String];
}

- (id)stringWithFileSystemRepresentation:(const char *)path length:(NSUInteger)length {
  return [NSString stringWithFileSystemRepresentation:path length:length];
}

- (id)displayNameAtPath:(id)path {
  return [path lastPathComponent];
}

- (id)contentsAtPath:(id)path {
  return [NSData dataWithContentsOfFile:path];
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

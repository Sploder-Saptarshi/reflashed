// Where the home folder and those in it are
#include "frameworks.h"

const char *fw_documents_path(void);

id NSHomeDirectory(void) {
  return [[NSString stringWithUTF8String:fw_documents_path()] stringByDeletingLastPathComponent];
}

id NSTemporaryDirectory(void) {
  return [NSHomeDirectory() stringByAppendingPathComponent:@"tmp/"];
}

enum {
  NSLibraryDirectory = 5,
  NSDocumentDirectory = 9,
  NSCachesDirectory = 13,
  NSApplicationSupportDirectory = 14,
};

static id nameOfDirectory(NSUInteger directory) {
  switch (directory) {
  case NSLibraryDirectory:
    return @"Library";
  case NSDocumentDirectory:
    return @"Documents";
  case NSCachesDirectory:
    return @"Library/Caches";
  case NSApplicationSupportDirectory:
    return @"Library/Application Support";
  default:
    return @"tmp";
  }
}

id NSSearchPathForDirectoriesInDomains(NSUInteger directory, NSUInteger domains, BOOL expandTilde) {
  (void)domains;
  (void)expandTilde;
  id path = [NSHomeDirectory() stringByAppendingPathComponent:nameOfDirectory(directory)];
  return [NSArray arrayWithObjects:path, nil];
}

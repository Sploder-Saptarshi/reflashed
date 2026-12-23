// NSFileHandle over the POSIX descriptors of the virtual file system (platform/system/file_system.c)
#include "frameworks.h"

int open(const char *, int, ...);
long read(int, void *, size_t);
long write(int, const void *, size_t);
int close(int);
long long lseek(int, long long, int);
int ftruncate(int, long long);
int fsync(int);

enum { READ, WRITE, READ_WRITE };  // open

enum { FROM_START, FROM_CURRENT, FROM_END };  // lseek

@interface NSFileHandle : NSObject {
@public
  int _fd;
  BOOL _closes;
}
@end

@implementation NSFileHandle

+ (id)openAt:(id)path flags:(int)flags {
  int fd = open(fw_utf8(path), flags);
  return fd < 0 ? nil : [[[self alloc] initWithFileDescriptor:fd closeOnDealloc:YES] autorelease];
}

+ (id)fileHandleForReadingAtPath:(id)path {
  return [self openAt:path flags:READ];
}

+ (id)fileHandleForWritingAtPath:(id)path {
  return [self openAt:path flags:WRITE];
}

+ (id)fileHandleForUpdatingAtPath:(id)path {
  return [self openAt:path flags:READ_WRITE];
}

+ (id)fileHandleWithStandardOutput {
  return [[[self alloc] initWithFileDescriptor:1 closeOnDealloc:NO] autorelease];
}

+ (id)fileHandleWithStandardError {
  return [[[self alloc] initWithFileDescriptor:2 closeOnDealloc:NO] autorelease];
}

+ (id)fileHandleWithNullDevice {
  return [[[self alloc] initWithFileDescriptor:-1 closeOnDealloc:NO] autorelease];
}

- (id)initWithFileDescriptor:(int)fd closeOnDealloc:(BOOL)closes {
  if ((self = [super init])) {
    _fd = fd;
    _closes = closes;
  }
  return self;
}

- (id)initWithFileDescriptor:(int)fd {
  return [self initWithFileDescriptor:fd closeOnDealloc:NO];
}

- (void)dealloc {
  if (_closes && _fd >= 0) {
    close(_fd);
  }
  [super dealloc];
}

- (int)fileDescriptor {
  return _fd;
}

- (void)closeFile {
  if (_fd >= 0) {
    close(_fd);
  }
  _fd = -1;
}

- (id)readDataOfLength:(NSUInteger)length {
  id data = [NSMutableData dataWithLength:length];
  long count = _fd < 0 ? 0 : read(_fd, [data mutableBytes], length);
  [data setLength:count > 0 ? count : 0];
  return data;
}

- (id)readDataToEndOfFile {
  id data = [NSMutableData data];
  char part[16384];
  long count;
  while (_fd >= 0 && (count = read(_fd, part, sizeof part)) > 0) {
    [data appendBytes:part length:count];
  }
  return data;
}

- (id)availableData {
  return [self readDataToEndOfFile];
}

- (void)writeData:(id)data {
  if (_fd >= 0) {
    write(_fd, [data bytes], [data length]);
  }
}

- (unsigned long long)offsetInFile {
  return _fd < 0 ? 0 : (unsigned long long)lseek(_fd, 0, FROM_CURRENT);
}

- (unsigned long long)seekToEndOfFile {
  return _fd < 0 ? 0 : (unsigned long long)lseek(_fd, 0, FROM_END);
}

- (void)seekToFileOffset:(unsigned long long)offset {
  if (_fd >= 0) {
    lseek(_fd, (long long)offset, FROM_START);
  }
}

- (void)truncateFileAtOffset:(unsigned long long)offset {
  if (_fd >= 0) {
    ftruncate(_fd, (long long)offset);
    lseek(_fd, (long long)offset, FROM_START);
  }
}

- (void)synchronizeFile {
  if (_fd >= 0) {
    fsync(_fd);
  }
}

@end

// NSFileHandle over the POSIX descriptors of the virtual file system (platform/system/file_system.c)
#include "frameworks.h"

int open(const char *, int, ...);
long read(int, void *, size_t);
long write(int, const void *, size_t);
int close(int);
long long lseek(int, long long, int);
int ftruncate(int, long long);
int fsync(int);

@interface NSFileHandle : NSObject {
@public
  int _fd;
  BOOL _close;
}
@end

@implementation NSFileHandle

+ (id)openAt:(id)p flags:(int)f {
  int fd = open(fw_utf8(p), f);
  return fd < 0 ? nil : [[[self alloc] initWithFileDescriptor:fd closeOnDealloc:YES] autorelease];
}

+ (id)fileHandleForReadingAtPath:(id)p {
  return [self openAt:p flags:0];
}

+ (id)fileHandleForWritingAtPath:(id)p {
  return [self openAt:p flags:1];
}

+ (id)fileHandleForUpdatingAtPath:(id)p {
  return [self openAt:p flags:2];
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

- (id)initWithFileDescriptor:(int)fd closeOnDealloc:(BOOL)c {
  if ((self = [super init])) {
    _fd = fd;
    _close = c;
  }
  return self;
}

- (id)initWithFileDescriptor:(int)fd {
  return [self initWithFileDescriptor:fd closeOnDealloc:NO];
}

- (void)dealloc {
  if (_close && _fd >= 0) {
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

- (id)readDataOfLength:(NSUInteger)n {
  id d = [NSMutableData dataWithLength:n];
  long k = _fd < 0 ? 0 : read(_fd, [d mutableBytes], n);
  [d setLength:k > 0 ? k : 0];
  return d;
}

- (id)readDataToEndOfFile {
  id d = [NSMutableData data];
  char b[16384];
  long k;
  while (_fd >= 0 && (k = read(_fd, b, sizeof b)) > 0) {
    [d appendBytes:b length:k];
  }
  return d;
}

- (id)availableData {
  return [self readDataToEndOfFile];
}

- (void)writeData:(id)d {
  if (_fd >= 0 || _fd == 1 || _fd == 2) {
    write(_fd, [d bytes], [d length]);
  }
}

- (unsigned long long)offsetInFile {
  return _fd < 0 ? 0 : (unsigned long long)lseek(_fd, 0, 1);
}

- (unsigned long long)seekToEndOfFile {
  return _fd < 0 ? 0 : (unsigned long long)lseek(_fd, 0, 2);
}

- (void)seekToFileOffset:(unsigned long long)o {
  if (_fd >= 0) {
    lseek(_fd, (long long)o, 0);
  }
}

- (void)truncateFileAtOffset:(unsigned long long)o {
  if (_fd >= 0) {
    ftruncate(_fd, (long long)o);
    lseek(_fd, (long long)o, 0);
  }
}

- (void)synchronizeFile {
  if (_fd >= 0) {
    fsync(_fd);
  }
}

@end

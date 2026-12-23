// NSError and NSException
#include "frameworks.h"

@interface NSError : NSObject {
@public
  id _domain, _info;
  NSInteger _code;
}
@end

@implementation NSError

+ (id)errorWithDomain:(id)d code:(NSInteger)c userInfo:(id)u {
  NSError *e = [[self alloc] init];
  e->_domain = [d copy];
  e->_code = c;
  e->_info = [u retain];
  return [e autorelease];
}

- (id)initWithDomain:(id)d code:(NSInteger)c userInfo:(id)u {
  _domain = [d copy];
  _code = c;
  _info = [u retain];
  return self;
}

- (void)dealloc {
  [_domain release];
  [_info release];
  [super dealloc];
}

- (id)domain {
  return _domain;
}

- (NSInteger)code {
  return _code;
}

- (id)userInfo {
  return _info;
}

- (id)localizedDescription {
  id d = [_info objectForKey:@"NSLocalizedDescription"];
  return d ? d : [NSString stringWithFormat:@"%@ error %d", _domain, _code];
}

- (id)description {
  return [self localizedDescription];
}

@end

@interface NSException : NSObject {
@public
  id _name, _reason, _info;
}
@end

@implementation NSException

+ (id)exceptionWithName:(id)n reason:(id)r userInfo:(id)u {
  NSException *e = [[self alloc] init];
  e->_name = [n copy];
  e->_reason = [r copy];
  e->_info = [u retain];
  return [e autorelease];
}

+ (void)raise:(id)name format:(id)fmt, ... {
  va_list ap;
  va_start(ap, fmt);
  id s = [[NSString alloc] initWithFormat:fmt arguments:ap];
  va_end(ap);
  char b[512];
  snprintf(b, sizeof b, "%s: %s", fw_utf8(name), fw_utf8(s));
  host_objc_unimpl("NSException raise", b);
}

- (void)raise {
  char b[512];
  snprintf(b, sizeof b, "%s: %s", fw_utf8(_name), fw_utf8(_reason));
  host_objc_unimpl("NSException raise", b);
}

- (id)name {
  return _name;
}

- (id)reason {
  return _reason;
}

- (id)userInfo {
  return _info;
}

@end

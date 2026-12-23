// Foundation services: notifications, bundle, user defaults, process info, run loop / timers, threads,
// locale, URLs, file manager.
#include "fw.h"

void host_locale(char *buf, int n);  // e.g. "en-US"
extern int fw_timer_add(double at, void (*fn)(void *), void *ctx);
extern void fw_timer_cancel(int id);
int fw_vfs_stat(const char *path, int *isdir, long *size);
int fw_vfs_mkdir(const char *path);
int fw_vfs_unlink(const char *path);
int fw_vfs_rename(const char *from, const char *to);
int fw_vfs_list(const char *dir, char *out, int n);  // names separated by \n
const char *fw_bundle_path(void);
const char *fw_documents_path(void);

// ---- NSNotificationCenter (synchronous delivery, as Apple's default center)
@interface NSNotification : NSObject {
@public
  id _name, _obj, _info;
}
@end
@implementation NSNotification

+ (id)notificationWithName:(id)n object:(id)o userInfo:(id)u {
  NSNotification *x = [[self alloc] init];
  x->_name = [n copy];
  x->_obj = [o retain];
  x->_info = [u retain];
  return [x autorelease];
}

+ (id)notificationWithName:(id)n object:(id)o {
  return [self notificationWithName:n object:o userInfo:nil];
}

- (void)dealloc {
  [_name release];
  [_obj release];
  [_info release];
  [super dealloc];
}

- (id)name {
  return _name;
}

- (id)object {
  return _obj;
}

- (id)userInfo {
  return _info;
}

@end

typedef struct {
  id observer;
  SEL sel;
  id name, obj;
  void *block;
} obs_t;

@interface NSNotificationCenter : NSObject {
  obs_t *_o;
  NSUInteger _n, _cap;
}
@end
@implementation NSNotificationCenter

+ (id)defaultCenter {
  static id c;
  if (!c) {
    c = [[self alloc] init];
  }
  return c;
}

- (void)addObserver:(id)o selector:(SEL)s name:(id)n object:(id)obj {
  if (_n == _cap) {
    _cap = _cap ? _cap * 2 : 32;
    _o = realloc(_o, _cap * sizeof(obs_t));
  }
  _o[_n++] = (obs_t){o, s, [n copy], obj, 0};
}

- (id)addObserverForName:(id)n object:(id)obj queue:(id)q usingBlock:(void (^)(id))b {
  (void)q;
  if (_n == _cap) {
    _cap = _cap ? _cap * 2 : 32;
    _o = realloc(_o, _cap * sizeof(obs_t));
  }
  id token = [[NSObject alloc] init];
  _o[_n++] = (obs_t){token, 0, [n copy], obj, _Block_copy(b)};
  return [token autorelease];
}

- (void)removeObserver:(id)o name:(id)n object:(id)obj {
  NSUInteger k = 0;
  for (NSUInteger i = 0; i < _n; i++) {
    BOOL match = _o[i].observer == o && (!n || [_o[i].name isEqual:n]) && (!obj || _o[i].obj == obj);
    if (match) {
      [_o[i].name release];
      if (_o[i].block) {
        _Block_release(_o[i].block);
      }
    } else {
      _o[k++] = _o[i];
    }
  }
  _n = k;
}

- (void)removeObserver:(id)o {
  [self removeObserver:o name:nil object:nil];
}

- (void)postNotification:(id)note {
  NSNotification *nt = note;
  NSUInteger n = _n;
  obs_t *copy = malloc(n * sizeof(obs_t) + 1);
  memcpy(copy, _o, n * sizeof(obs_t));
  for (NSUInteger i = 0; i < n; i++) {
    obs_t *ob = &copy[i];
    if (ob->name && ![ob->name isEqual:nt->_name]) {
      continue;
    }
    if (ob->obj && ob->obj != nt->_obj) {
      continue;
    }
    BOOL still = NO;
    for (NSUInteger j = 0; j < _n; j++) {
      if (_o[j].observer == ob->observer && _o[j].sel == ob->sel && _o[j].block == ob->block) {
        still = YES;
      }
    }
    if (!still) {
      continue;
    }
    if (ob->block) {
      ((void (^)(id))ob->block)(note);
    } else {
      fw_perform(ob->observer, ob->sel, note, nil);
    }
  }
  free(copy);
}

- (void)postNotificationName:(id)n object:(id)o userInfo:(id)u {
  [self postNotification:[NSNotification notificationWithName:n object:o userInfo:u]];
}

- (void)postNotificationName:(id)n object:(id)o {
  [self postNotificationName:n object:o userInfo:nil];
}

@end

// ---- NSBundle: the app bundle lives in the virtual file system at fw_bundle_path()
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

// ---- NSUserDefaults (kept in a plist in the documents directory)
@interface NSUserDefaults : NSObject {
@public
  id _d;
}
@end
@implementation NSUserDefaults

+ (id)standardUserDefaults {
  static NSUserDefaults *u;
  if (!u) {
    u = [[self alloc] init];
    extern id fw_plist_read_file(id);
    id d = fw_plist_read_file([[NSString stringWithUTF8String:fw_documents_path()]
        stringByAppendingPathComponent:@".defaults.plist"]);
    u->_d = d ? [d mutableCopy] : [[NSMutableDictionary alloc] init];
  }
  return u;
}

- (id)objectForKey:(id)k {
  return [_d objectForKey:k];
}

- (void)setObject:(id)o forKey:(id)k {
  if (o) {
    [_d setObject:o forKey:k];
  } else {
    [_d removeObjectForKey:k];
  }
}

- (void)removeObjectForKey:(id)k {
  [_d removeObjectForKey:k];
}

- (id)stringForKey:(id)k {
  id o = [_d objectForKey:k];
  return [o isKindOfClass:objc_lookUpClass("NSString")]   ? o
         : [o isKindOfClass:objc_lookUpClass("NSNumber")] ? [o stringValue]
                                                          : nil;
}

- (id)arrayForKey:(id)k {
  id o = [_d objectForKey:k];
  return [o isKindOfClass:objc_lookUpClass("NSArray")] ? o : nil;
}

- (id)dictionaryForKey:(id)k {
  id o = [_d objectForKey:k];
  return [o isKindOfClass:objc_lookUpClass("NSDictionary")] ? o : nil;
}

- (id)dataForKey:(id)k {
  id o = [_d objectForKey:k];
  return [o isKindOfClass:objc_lookUpClass("NSData")] ? o : nil;
}

- (BOOL)boolForKey:(id)k {
  return [[_d objectForKey:k] boolValue];
}

- (NSInteger)integerForKey:(id)k {
  return [[_d objectForKey:k] intValue];
}

- (float)floatForKey:(id)k {
  return [[_d objectForKey:k] floatValue];
}

- (double)doubleForKey:(id)k {
  return [[_d objectForKey:k] doubleValue];
}

- (void)setBool:(BOOL)v forKey:(id)k {
  [self setObject:[NSNumber numberWithBool:v] forKey:k];
}

- (void)setInteger:(NSInteger)v forKey:(id)k {
  [self setObject:[NSNumber numberWithInt:v] forKey:k];
}

- (void)setFloat:(float)v forKey:(id)k {
  [self setObject:[NSNumber numberWithFloat:v] forKey:k];
}

- (void)setDouble:(double)v forKey:(id)k {
  [self setObject:[NSNumber numberWithDouble:v] forKey:k];
}

- (void)registerDefaults:(id)d {
  for (id k in d) {
    if (![_d objectForKey:k]) {
      [_d setObject:[d objectForKey:k] forKey:k];
    }
  }
}

- (BOOL)synchronize {
  return [_d writeToFile:[[NSString stringWithUTF8String:fw_documents_path()]
                             stringByAppendingPathComponent:@".defaults.plist"]
              atomically:YES];
}

- (id)dictionaryRepresentation {
  return [[_d copy] autorelease];
}

@end

// ---- NSProcessInfo
@interface NSProcessInfo : NSObject
@end
@implementation NSProcessInfo

+ (id)processInfo {
  static id p;
  if (!p) {
    p = [[self alloc] init];
  }
  return p;
}

- (id)processName {
  return @"AIR";
}

- (int)processIdentifier {
  return 1;
}

- (id)environment {
  return [NSDictionary dictionary];
}

- (id)arguments {
  return [NSArray arrayWithObjects:@"AIR", nil];
}

- (id)hostName {
  return @"localhost";
}

- (id)operatingSystemVersionString {
  return @"Version 12.0";
}

- (unsigned long long)physicalMemory {
  return 2048ull << 20;
}

- (NSUInteger)processorCount {
  return 1;
}

- (NSUInteger)activeProcessorCount {
  return 1;
}

- (double)systemUptime {
  return host_now() / 1000.0;
}

- (id)globallyUniqueString {
  char b[48];
  snprintf(b, sizeof b, "%08X-%04X", (unsigned)host_date(), (unsigned)host_now() & 0xffff);
  return fw_str(b);
}

- (BOOL)isLowPowerModeEnabled {
  return NO;
}

@end

// ---- run loop and timers (the host's event loop runs them: see fw_tick)
@interface NSTimer : NSObject {
@public
  id _target, _info;
  SEL _sel;
  double _interval;
  BOOL _repeats, _valid;
  int _id;
  void *_block;
  double _fire;
}
@end
static void timer_fire(void *c);
@implementation NSTimer

+ (id)timerWithTimeInterval:(NSTimeInterval)t target:(id)tg selector:(SEL)s userInfo:(id)u repeats:(BOOL)r {
  NSTimer *x = [[self alloc] init];
  x->_target = [tg retain];
  x->_sel = s;
  x->_info = [u retain];
  x->_interval = t < 0.0001 ? 0.0001 : t;
  x->_repeats = r;
  x->_valid = YES;
  return [x autorelease];
}

+ (id)scheduledTimerWithTimeInterval:(NSTimeInterval)t
                              target:(id)tg
                            selector:(SEL)s
                            userInfo:(id)u
                             repeats:(BOOL)r {
  id x = [self timerWithTimeInterval:t target:tg selector:s userInfo:u repeats:r];
  [[objc_lookUpClass("NSRunLoop") currentRunLoop] addTimer:x forMode:nil];
  return x;
}

+ (id)timerWithTimeInterval:(NSTimeInterval)t repeats:(BOOL)r block:(void (^)(id))b {
  NSTimer *x = [self timerWithTimeInterval:t target:nil selector:0 userInfo:nil repeats:r];
  x->_block = _Block_copy(b);
  return x;
}

+ (id)scheduledTimerWithTimeInterval:(NSTimeInterval)t repeats:(BOOL)r block:(void (^)(id))b {
  id x = [self timerWithTimeInterval:t repeats:r block:b];
  [[objc_lookUpClass("NSRunLoop") currentRunLoop] addTimer:x forMode:nil];
  return x;
}

- (void)dealloc {
  [_target release];
  [_info release];
  if (_block) {
    _Block_release(_block);
  }
  [super dealloc];
}

- (void)schedule {
  if (_valid && !_id) {
    _fire = host_now() + _interval * 1000;
    [self retain];
    _id = fw_timer_add(_fire, timer_fire, self);
  }
}

- (void)fire {
  if (!_valid) {
    return;
  }
  if (_block) {
    ((void (^)(id))_block)(self);
  } else {
    fw_perform(_target, _sel, self, nil);
  }
}

- (void)invalidate {
  if (!_valid) {
    return;
  }
  _valid = NO;
  if (_id) {
    fw_timer_cancel(_id);
    _id = 0;
    [self release];
  }
}

- (BOOL)isValid {
  return _valid;
}

- (id)userInfo {
  return _info;
}

- (NSTimeInterval)timeInterval {
  return _interval;
}

- (id)fireDate {
  return [objc_lookUpClass("NSDate") dateWithTimeIntervalSinceNow:(_fire - host_now()) / 1000.0];
}

- (void)setFireDate:(id)d {
  double ms = [d timeIntervalSinceNow] * 1000;
  if (_id) {
    fw_timer_cancel(_id);
    _id = 0;
    [self release];
  }
  if (_valid) {
    _fire = host_now() + ms;
    [self retain];
    _id = fw_timer_add(_fire, timer_fire, self);
  }
}

- (void)setTolerance:(double)t {
  (void)t;
}

@end

static void timer_fire(void *c) {
  NSTimer *t = c;
  t->_id = 0;
  [t fire];
  if (t->_valid && t->_repeats) {  // next slot after now, as a repeating NSTimer skips missed fires
    double now = host_now();
    t->_fire += t->_interval * 1000;
    if (t->_fire < now) {
      t->_fire = now + t->_interval * 1000;
    }
    t->_id = fw_timer_add(t->_fire, timer_fire, t);
  } else {
    t->_valid = NO;
    [t release];
  }
}

@interface NSRunLoop : NSObject
@end
@implementation NSRunLoop

// one object: what is added goes to the calling thread's loop
+ (id)currentRunLoop {
  static id r;
  if (!r) {
    r = [[self alloc] init];
  }
  return r;
}

+ (id)mainRunLoop {
  return [self currentRunLoop];
}

- (void)addTimer:(NSTimer *)t forMode:(id)m {
  (void)m;
  [t schedule];
}

- (void)addPort:(id)p forMode:(id)m {
  (void)p;
  (void)m;
}

- (void)run {
  host_objc_unimpl("NSRunLoop", "run (the host event loop runs instead)");
}

- (BOOL)runMode:(id)m beforeDate:(id)d {
  (void)m;
  (void)d;
  extern double fw_tick(void);
  fw_tick();
  return YES;
}

- (void)runUntilDate:(id)d {
  (void)d;
  extern double fw_tick(void);
  fw_tick();
}

- (void *)getCFRunLoop {
  return fw_self();
}

- (id)currentMode {
  return @"kCFRunLoopDefaultMode";
}

@end

// ---- NSThread: the page's thread and those of workers (platform/system/green.c)
@interface NSThread : NSObject {
@public
  id _dict, _name;
}
@end
@implementation NSThread
static NSThread *mainOne;

static NSThread *threadObject(void) {
  NSThread *t = [[NSThread alloc] init];
  t->_dict = [[NSMutableDictionary alloc] init];
  return t;
}

+ (id)mainThread {
  if (!mainOne) {
    mainOne = threadObject();
  }
  return mainOne;
}

+ (id)currentThread {
  if (fw_self() == fw_main()) {
    return [self mainThread];
  }
  void **t = reflashed_thread_ns();
  if (!*t) {
    *t = threadObject();
  }
  return *t;
}

+ (BOOL)isMainThread {
  return fw_self() == fw_main();
}

- (BOOL)isMainThread {
  return self == mainOne;
}

+ (BOOL)isMultiThreaded {
  return NO;
}

+ (void)sleepForTimeInterval:(NSTimeInterval)t {
  extern int usleep(unsigned);
  usleep((unsigned)(t * 1e6));
}

+ (void)detachNewThreadSelector:(SEL)s toTarget:(id)t withObject:(id)o {
  [t performSelector:s withObject:o afterDelay:0];
}

- (id)threadDictionary {
  return _dict;
}

- (id)name {
  return _name;
}

- (void)setName:(id)n {
  [n retain];
  [_name release];
  _name = n;
}

- (BOOL)isExecuting {
  return YES;
}

- (BOOL)isFinished {
  return NO;
}

- (void)setThreadPriority:(double)p {
  (void)p;
}

- (void)setStackSize:(NSUInteger)s {
  (void)s;
}

@end

@interface NSLock : NSObject
@end
@implementation NSLock

- (void)lock {
}

- (void)unlock {
}

- (BOOL)tryLock {
  return YES;
}

- (BOOL)lockBeforeDate:(id)d {
  (void)d;
  return YES;
}

- (void)setName:(id)n {
  (void)n;
}

@end
@interface NSRecursiveLock : NSLock
@end
@implementation NSRecursiveLock
@end
@interface NSCondition : NSLock
@end
@implementation NSCondition

- (void)wait {
}

- (BOOL)waitUntilDate:(id)d {
  (void)d;
  return NO;
}

- (void)signal {
}

- (void)broadcast {
}

@end

// ---- NSLocale
@interface NSLocale : NSObject {
@public
  id _id;
}
@end
@implementation NSLocale

+ (id)currentLocale {
  static NSLocale *l;
  if (!l) {
    char b[64];
    host_locale(b, 64);
    l = [[self alloc] init];
    id s = [fw_str(b) stringByReplacingOccurrencesOfString:@"-" withString:@"_"];
    l->_id = [s retain];
  }
  return l;
}

+ (id)systemLocale {
  return [self currentLocale];
}

+ (id)autoupdatingCurrentLocale {
  return [self currentLocale];
}

+ (id)preferredLanguages {
  char b[64];
  host_locale(b, 64);
  return [NSArray arrayWithObjects:fw_str(b), nil];
}

+ (id)canonicalLocaleIdentifierFromString:(id)s {
  return [s stringByReplacingOccurrencesOfString:@"-" withString:@"_"];
}

+ (id)canonicalLanguageIdentifierFromString:(id)s {
  return [s stringByReplacingOccurrencesOfString:@"_" withString:@"-"];
}

+ (id)localeWithLocaleIdentifier:(id)i {
  NSLocale *l = [[[self alloc] init] autorelease];
  l->_id = [i copy];
  return l;
}

- (id)initWithLocaleIdentifier:(id)i {
  _id = [i copy];
  return self;
}

- (id)localeIdentifier {
  return _id;
}

- (id)objectForKey:(id)k {
  id parts = [_id componentsSeparatedByString:@"_"];
  if ([k isEqual:@"kCFLocaleLanguageCodeKey"] || [k isEqual:@"NSLocaleLanguageCode"]) {
    return [parts objectAtIndex:0];
  }
  if ([k isEqual:@"kCFLocaleCountryCodeKey"] || [k isEqual:@"NSLocaleCountryCode"]) {
    return [parts count] > 1 ? [parts lastObject] : nil;
  }
  if ([k isEqual:@"kCFLocaleDecimalSeparatorKey"] || [k isEqual:@"NSLocaleDecimalSeparator"]) {
    return @".";
  }
  if ([k isEqual:@"kCFLocaleGroupingSeparatorKey"] || [k isEqual:@"NSLocaleGroupingSeparator"]) {
    return @",";
  }
  if ([k isEqual:@"kCFLocaleIdentifierKey"] || [k isEqual:@"NSLocaleIdentifier"]) {
    return _id;
  }
  return nil;
}

- (id)displayNameForKey:(id)k value:(id)v {
  (void)k;
  return v;
}

- (id)languageCode {
  return [[_id componentsSeparatedByString:@"_"] objectAtIndex:0];
}

- (id)countryCode {
  id p = [_id componentsSeparatedByString:@"_"];
  return [p count] > 1 ? [p lastObject] : nil;
}

@end

// ---- NSURL
@interface NSURL : NSObject {
@public
  id _s;
  BOOL _file;
}
@end
@implementation NSURL

+ (id)URLWithString:(id)s {
  return [[[self alloc] initWithString:s] autorelease];
}

+ (id)URLWithString:(id)s relativeToURL:(id)base {
  if (!base || [s rangeOfString:@"://"].location != NSNotFound) {
    return [self URLWithString:s];
  }
  id b = [base absoluteString];
  if ([s hasPrefix:@"/"]) {
    NSRange r = [b rangeOfString:@"/"
                         options:0
                           range:(NSRange){[b rangeOfString:@"://"].location + 3,
                                           [b length] - [b rangeOfString:@"://"].location - 3}];
    return [self URLWithString:[(r.location == NSNotFound ? b : [b substringToIndex:r.location])
                                   stringByAppendingString:s]];
  }
  return [self URLWithString:[[b stringByDeletingLastPathComponent] stringByAppendingFormat:@"/%@", s]];
}

+ (id)fileURLWithPath:(id)p {
  NSURL *u = [[[self alloc] init] autorelease];
  u->_s = [[@"file://" stringByAppendingString:p] retain];
  u->_file = YES;
  return u;
}

+ (id)fileURLWithPath:(id)p isDirectory:(BOOL)d {
  (void)d;
  return [self fileURLWithPath:p];
}

- (id)initWithString:(id)s {
  if (!s) {
    [self release];
    return nil;
  }
  _s = [s copy];
  _file = [s hasPrefix:@"file:"];
  return self;
}

- (id)initFileURLWithPath:(id)p {
  _s = [[@"file://" stringByAppendingString:p] retain];
  _file = YES;
  return self;
}

- (id)initFileURLWithPath:(id)p isDirectory:(BOOL)d {
  (void)d;
  return [self initFileURLWithPath:p];
}

- (void)dealloc {
  [_s release];
  [super dealloc];
}

- (id)absoluteString {
  return _s;
}

- (id)absoluteURL {
  return self;
}

- (id)relativeString {
  return _s;
}

- (id)description {
  return _s;
}

- (BOOL)isFileURL {
  return _file;
}

- (id)scheme {
  NSRange r = [_s rangeOfString:@":"];
  return r.location == NSNotFound ? nil : [_s substringToIndex:r.location];
}

- (id)afterScheme {
  NSRange r = [_s rangeOfString:@"://"];
  return r.location == NSNotFound ? _s : [_s substringFromIndex:r.location + 3];
}

- (id)host {
  if (_file) {
    return nil;
  }
  id a = [self afterScheme];
  NSRange r = [a rangeOfString:@"/"];
  id h = r.location == NSNotFound ? a : [a substringToIndex:r.location];
  NSRange at = [h rangeOfString:@"@"];
  if (at.location != NSNotFound) {
    h = [h substringFromIndex:at.location + 1];
  }
  NSRange c = [h rangeOfString:@":"];
  return c.location == NSNotFound ? h : [h substringToIndex:c.location];
}

- (id)port {
  if (_file) {
    return nil;
  }
  id a = [self afterScheme];
  NSRange r = [a rangeOfString:@"/"];
  id h = r.location == NSNotFound ? a : [a substringToIndex:r.location];
  NSRange c = [h rangeOfString:@":" options:4];
  return c.location == NSNotFound ? nil
                                  : [NSNumber numberWithInt:[[h substringFromIndex:c.location + 1] intValue]];
}

- (id)path {
  id a = [self afterScheme];
  if (!_file) {
    NSRange r = [a rangeOfString:@"/"];
    a = r.location == NSNotFound ? @"" : [a substringFromIndex:r.location];
  }
  NSRange q = [a rangeOfString:@"?"];
  if (q.location != NSNotFound) {
    a = [a substringToIndex:q.location];
  }
  NSRange f = [a rangeOfString:@"#"];
  if (f.location != NSNotFound) {
    a = [a substringToIndex:f.location];
  }
  return [a stringByRemovingPercentEncoding];
}

- (id)query {
  NSRange q = [_s rangeOfString:@"?"];
  if (q.location == NSNotFound) {
    return nil;
  }
  id r = [_s substringFromIndex:q.location + 1];
  NSRange f = [r rangeOfString:@"#"];
  return f.location == NSNotFound ? r : [r substringToIndex:f.location];
}

- (id)fragment {
  NSRange f = [_s rangeOfString:@"#"];
  return f.location == NSNotFound ? nil : [_s substringFromIndex:f.location + 1];
}

- (id)lastPathComponent {
  return [[self path] lastPathComponent];
}

- (id)pathExtension {
  return [[self path] pathExtension];
}

- (id)pathComponents {
  return [[self path] pathComponents];
}

- (id)URLByAppendingPathComponent:(id)c {
  return [NSURL URLWithString:[_s stringByAppendingPathComponent:c]];
}

- (id)URLByDeletingLastPathComponent {
  return [NSURL URLWithString:[_s stringByDeletingLastPathComponent]];
}

- (const char *)fileSystemRepresentation {
  return [[self path] UTF8String];
}

- (BOOL)isEqual:(id)o {
  return [o isKindOfClass:objc_lookUpClass("NSURL")] && [_s isEqual:((NSURL *)o)->_s];
}

- (NSUInteger)hash {
  return [_s hash];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self retain];
}

- (BOOL)getResourceValue:(id *)v forKey:(id)k error:(id *)e {
  (void)k;
  if (v) {
    *v = nil;
  }
  if (e) {
    *e = nil;
  }
  return NO;
}

- (BOOL)setResourceValue:(id)v forKey:(id)k error:(id *)e {
  (void)v;
  (void)k;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (BOOL)checkResourceIsReachableAndReturnError:(id *)e {
  if (e) {
    *e = nil;
  }
  int d;
  long s;
  return fw_vfs_stat(fw_utf8([self path]), &d, &s) == 0;
}

@end

// ---- NSFileManager over the virtual file system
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

// NSSearchPathForDirectoriesInDomains: documents 9, library 5, caches 13, application support 14, temporary
id NSSearchPathForDirectoriesInDomains(NSUInteger dir, NSUInteger mask, BOOL expand) {
  (void)mask;
  (void)expand;
  id home = [[NSString stringWithUTF8String:fw_documents_path()] stringByDeletingLastPathComponent];
  id p = dir == 9    ? @"Documents"
         : dir == 5  ? @"Library"
         : dir == 13 ? @"Library/Caches"
         : dir == 14 ? @"Library/Application Support"
                     : @"tmp";
  return [NSArray arrayWithObjects:[home stringByAppendingPathComponent:p], nil];
}

id NSHomeDirectory(void) {
  return [[NSString stringWithUTF8String:fw_documents_path()] stringByDeletingLastPathComponent];
}

id NSTemporaryDirectory(void) {
  return [NSHomeDirectory() stringByAppendingPathComponent:@"tmp/"];
}

id NSStringFromClass(Class c) {
  return c ? fw_str(class_getName(c)) : nil;
}

Class NSClassFromString(id s) {
  return s ? objc_lookUpClass(fw_utf8(s)) : Nil;
}

id NSStringFromSelector(SEL s) {
  return s ? fw_str(sel_getName(s)) : nil;
}

SEL NSSelectorFromString(id s) {
  return s ? sel_registerName(fw_utf8(s)) : 0;
}

id NSStringFromCGRect(CGRect r) {
  return [NSString
      stringWithFormat:@"{{%g, %g}, {%g, %g}}", r.origin.x, r.origin.y, r.size.width, r.size.height];
}

id NSStringFromCGPoint(CGPoint p) {
  return [NSString stringWithFormat:@"{%g, %g}", p.x, p.y];
}

id NSStringFromCGSize(CGSize s) {
  return [NSString stringWithFormat:@"{%g, %g}", s.width, s.height];
}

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

// NSFileHandle over the VFS's POSIX descriptors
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

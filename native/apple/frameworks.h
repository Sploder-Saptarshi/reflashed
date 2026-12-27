// Shared declarations for the browser re-implementation of the Apple framework subset AIR's iOS code uses.
// Compiled as Objective-C for armv7-apple-ios (AIR's ABI: 32-bit NSInteger/CGFloat=float, softfp) and then
// sent through native/retarget/retarget.sh like AIR's own modules. Manual retain/release, as AIR was
// built.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

typedef signed char BOOL;
#define YES ((BOOL)1)
#define NO ((BOOL)0)
typedef int NSInteger;
typedef unsigned int NSUInteger;
typedef float CGFloat;
typedef double NSTimeInterval;
typedef unsigned short unichar;

typedef struct {
  NSUInteger location, length;
} NSRange;

typedef struct {
  CGFloat x, y;
} CGPoint;

typedef struct {
  CGFloat width, height;
} CGSize;

typedef struct {
  CGPoint origin;
  CGSize size;
} CGRect;

typedef struct {
  CGFloat a, b, c, d, tx, ty;
} CGAffineTransform;

typedef struct {
  CGFloat top, left, bottom, right;
} UIEdgeInsets;

#define NSNotFound 0x7fffffff

typedef enum { NSOrderedAscending = -1, NSOrderedSame, NSOrderedDescending } NSComparisonResult;

typedef void (*IMP)(void);  // id, Class and SEL are the compiler's own types
#define nil ((id)0)
#define Nil ((Class)0)

// libc (c-library/) and runtime (apple/objc-runtime.c)
void *malloc(size_t);
void *calloc(size_t, size_t);
void free(void *);
void *realloc(void *, size_t);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strcpy(char *, const char *);
char *strchr(const char *, int);
int vsnprintf(char *, size_t, const char *, va_list);
int snprintf(char *, size_t, const char *, ...);
double strtod(const char *, char **);
long strtol(const char *, char **, int);
Class objc_lookUpClass(const char *);
Class object_getClass(id);
Class class_getSuperclass(Class);
const char *class_getName(Class);
int class_respondsToSelector(Class, SEL);
id class_createInstance(Class, size_t);
void object_dispose(id);
SEL sel_registerName(const char *);
const char *sel_getName(SEL);
IMP objc_msg_lookup(id, SEL);
void _objc_rootRetain(id);
int _objc_rootRelease(id);
uint32_t _objc_rootRetainCount(id);
void *_Block_copy(const void *);
void _Block_release(const void *);

// host (JS) services, see reflashed/player
void host_log(const char *s, int n);
void host_objc_unimpl(const char *cls, const char *what);
double host_now(void);  // ms, monotonic
double host_date(void);  // ms since 1970

#define UNIMPL(what) host_objc_unimpl(class_getName(object_getClass((id)self)), what)

__attribute__((objc_root_class))

@interface NSObject {
  Class isa;
}
+ (id)alloc;
+ (id)allocWithZone:(void *)z;
+ (id)new;
+ (Class)class;
+ (Class)superclass;
+ (id)self;
+ (BOOL)instancesRespondToSelector:(SEL)s;
+ (BOOL)isSubclassOfClass:(Class)c;
+ (void)initialize;
+ (void)load;
- (id)init;
- (void)dealloc;
- (id)retain;
- (oneway void)release;
- (id)autorelease;
- (NSUInteger)retainCount;
- (Class)class;
- (Class)superclass;
- (id)self;
- (BOOL)isKindOfClass:(Class)c;
- (BOOL)isMemberOfClass:(Class)c;
- (BOOL)respondsToSelector:(SEL)s;
- (BOOL)conformsToProtocol:(id)p;
- (BOOL)isEqual:(id)o;
- (NSUInteger)hash;
- (id)copy;
- (id)mutableCopy;
- (id)copyWithZone:(void *)z;
- (id)mutableCopyWithZone:(void *)z;
- (id)description;
- (id)debugDescription;
- (id)performSelector:(SEL)s;
- (id)performSelector:(SEL)s withObject:(id)a;
- (id)performSelector:(SEL)s withObject:(id)a withObject:(id)b;
- (void)performSelector:(SEL)s withObject:(id)a afterDelay:(NSTimeInterval)d;
- (void)performSelectorOnMainThread:(SEL)s withObject:(id)a waitUntilDone:(BOOL)w;
- (void)doesNotRecognizeSelector:(SEL)s;
- (BOOL)isProxy;
- (void *)zone;
@end

@protocol NSCopying
- (id)copyWithZone:(void *)z;
@end

@interface NSString : NSObject
- (NSUInteger)length;
- (unichar)characterAtIndex:(NSUInteger)i;
- (const char *)UTF8String;
- (void)getCharacters:(unichar *)buf range:(NSRange)r;
+ (id)stringWithUTF8String:(const char *)s;
+ (id)stringWithFormat:(id)fmt, ...;
+ (id)string;
+ (id)stringWithCharacters:(const unichar *)c length:(NSUInteger)n;
+ (id)stringWithString:(id)s;
- (id)initWithUTF8String:(const char *)s;
- (id)initWithCharacters:(const unichar *)c length:(NSUInteger)n;
- (id)initWithFormat:(id)fmt arguments:(va_list)ap;
- (id)initWithFormat:(id)fmt, ...;
- (id)initWithBytes:(const void *)b length:(NSUInteger)n encoding:(NSUInteger)e;
- (BOOL)isEqualToString:(id)o;
- (NSRange)rangeOfString:(id)s options:(NSUInteger)o range:(NSRange)r;
- (id)initWithString:(id)s;
- (id)initWithCapacity:(NSUInteger)n;
- (id)initWithCString:(const char *)s encoding:(NSUInteger)e;
- (id)initWithData:(id)d encoding:(NSUInteger)e;
- (BOOL)hasPrefix:(id)p;
- (id)substringFromIndex:(NSUInteger)i;
@end

@interface NSCharacterSet : NSObject
- (BOOL)characterIsMember:(unichar)c;
@end

@interface NSMutableString : NSString
- (void)appendString:(id)s;
- (void)appendFormat:(id)fmt, ...;
- (void)replaceCharactersInRange:(NSRange)r withString:(id)s;
@end

// UTF-16 string storage shared by every concrete string class
@interface NSStringImpl : NSMutableString {
@public
  unichar *_c;
  NSUInteger _n, _cap;
  char *_utf8;
}
@end

@interface NSConstantString : NSString {
@public
  int _flags;
  const void *_p;
  int _n;
}
@end

// send a run-time selector with its compiled signature (performSelector:, target/action)
id fw_perform(id self, SEL s, id a, id b);
id fw_str(const char *utf8);  // autoreleased NSString from UTF-8
id fw_strn(const unichar *c, NSUInteger n);  // autoreleased NSString from UTF-16
NSUInteger fw_strlen(id s);
// pointer to s's UTF-16 (tmp if needed)
const unichar *fw_strchars(id s, unichar *tmp, NSUInteger tmpn);
const char *fw_utf8(id s);  // UTF-8 owned by s (or an autoreleased buffer)

// threads (platform/threads/green_threads.c): whose run loop a timer, source or connection belongs to
void *reflashed_thread_self(void);
void *reflashed_thread_mainthread(void);
void **reflashed_thread_ns(void);
void reflashed_loop_wake(void *thread);
#define fw_self() reflashed_thread_self()
#define fw_main() reflashed_thread_mainthread()

// what a turn of a thread's loop does (fw_tick, Foundation/RunLoopTimers.m)
void fw_run_sources(void);
void fw_net_poll(void);
void fw_audio_poll(void);
BOOL fw_net_busy(void);  // whether the thread waits for the network
void fw_net_drop(void *thread);  // the thread ended

void NSLog(id format, ...);

@interface NSAutoreleasePool : NSObject
+ (void)addObject:(id)o;
- (void)drain;
@end

id fw_pool_push(void);
void fw_pool_pop(id pool);

@interface NSEnumerator : NSObject
- (id)nextObject;
- (id)allObjects;
@end

@interface NSNumber : NSObject
+ (id)numberWithInt:(int)v;
+ (id)numberWithUnsignedInt:(unsigned)v;
+ (id)numberWithBool:(BOOL)v;
+ (id)numberWithDouble:(double)v;
+ (id)numberWithFloat:(float)v;
+ (id)numberWithLongLong:(long long)v;
+ (id)numberWithInteger:(NSInteger)v;
+ (id)numberWithUnsignedInteger:(NSUInteger)v;
- (int)intValue;
- (double)doubleValue;
- (float)floatValue;
- (BOOL)boolValue;
- (long long)longLongValue;
- (NSInteger)integerValue;
- (NSUInteger)unsignedIntegerValue;
- (unsigned)unsignedIntValue;
@end

@interface NSArray : NSObject
- (NSUInteger)count;
- (id)objectAtIndex:(NSUInteger)i;
- (id)lastObject;
+ (id)array;
+ (id)arrayWithObjects:(id)o, ...;
+ (id)arrayWithObjects:(const id *)o count:(NSUInteger)n;
@end

@interface NSMutableArray : NSArray
- (void)addObject:(id)o;
- (void)removeLastObject;
- (void)removeObjectAtIndex:(NSUInteger)i;
- (void)insertObject:(id)o atIndex:(NSUInteger)i;
@end

@interface NSDictionary : NSObject
- (NSUInteger)count;
- (id)objectForKey:(id)k;
+ (id)dictionary;
@end

@interface NSMutableDictionary : NSDictionary
- (void)setObject:(id)o forKey:(id)k;
- (void)removeObjectForKey:(id)k;
- (id)fwRetainKeys;  // from now on keys are retained, not copied, as a set needs
@end

@interface NSData : NSObject
- (const void *)bytes;
- (NSUInteger)length;
+ (id)dataWithBytes:(const void *)b length:(NSUInteger)n;
- (BOOL)writeToFile:(id)p atomically:(BOOL)a;
+ (id)dataWithContentsOfFile:(id)p;
- (id)initWithBytesNoCopy:(void *)b length:(NSUInteger)n freeWhenDone:(BOOL)f;
@end

@interface NSMutableData : NSData
- (void *)mutableBytes;
- (void)appendBytes:(const void *)b length:(NSUInteger)n;
- (void)setLength:(NSUInteger)n;
@end

@interface NSData (FW)
- (id)initWithBytes:(const void *)b length:(NSUInteger)n;
- (id)initWithContentsOfFile:(id)p;
@end

typedef struct {
  unsigned long state;
  id *itemsPtr;
  unsigned long *mutationsPtr;
  unsigned long extra[5];
} NSFastEnumerationState;

// countByEnumeratingWithState: of a class that keeps its items in one array: all of them at once
static inline NSUInteger fw_enumerate_all(NSFastEnumerationState *st, id *items, NSUInteger n,
                                          unsigned long *mutations) {
  if (st->state) {
    return 0;
  }
  st->state = 1;
  st->itemsPtr = items;
  st->mutationsPtr = mutations;
  return n;
}

// Signatures for messages sent to `id` across the framework (an undeclared method would be assumed to return
// id, which is the wrong ABI for structs, doubles and 64-bit integers).
@interface NSObject (FWSignatures)
+ (id)numberWithUnsignedLongLong:(unsigned long long)v;
+ (id)valueWithCGRect:(CGRect)r;
+ (id)valueWithCGPoint:(CGPoint)p;
+ (id)valueWithCGSize:(CGSize)s;
+ (id)dateWithTimeIntervalSince1970:(double)t;
+ (id)dataWithLength:(NSUInteger)n;
- (void *)mutableBytes;
- (void)setLength:(NSUInteger)n;
- (void)appendBytes:(const void *)b length:(NSUInteger)n;
- (unsigned long long)unsignedLongLongValue;
+ (id)dictionaryWithObject:(id)o forKey:(id)k;
- (NSInteger)code;
- (id)initWithLongLong:(long long)v;
- (id)initWithObjects:(id)o, ...;
- (id)initWithObjectsAndKeys:(id)o, ...;
- (void)connection:(id)c didFailWithError:(id)e;
- (void)connection:(id)c didReceiveData:(id)d;
- (void)connection:(id)c didReceiveResponse:(id)r;
- (void)connectionDidFinishLoading:(id)c;
+ (id)arrayWithContentsOfFile:(id)p;
+ (id)currentRunLoop;
+ (id)data;
+ (id)dataWithBytesNoCopy:(void *)b length:(NSUInteger)n freeWhenDone:(BOOL)f;
+ (id)date;
+ (id)dateWithTimeIntervalSinceNow:(double)t;
+ (id)defaultManager;
+ (id)dictionaryWithObjectsAndKeys:(id)o, ...;
+ (id)errorWithDomain:(id)d code:(NSInteger)c userInfo:(id)u;
+ (id)fileURLWithPath:(id)p;
+ (id)imageWithCGImage:(void *)i scale:(CGFloat)s orientation:(NSInteger)o;
+ (id)mainScreen;
+ (id)stringWithFileSystemRepresentation:(const char *)p length:(NSUInteger)n;
+ (id)whitespaceCharacterSet;
- (void *)CGImage;
- (void)URLSession:(id)s dataTask:(id)t didReceiveData:(id)d;
- (void)URLSession:(id)s dataTask:(id)t didReceiveResponse:(id)r completionHandler:(void (^)(NSInteger))h;
- (void)URLSession:(id)s task:(id)t didCompleteWithError:(id)e;
- (void)addObserver:(id)o selector:(SEL)s name:(id)n object:(id)obj;
- (void)removeObserver:(id)o;
- (void)postNotificationName:(id)n object:(id)o userInfo:(id)u;
- (void)alertView:(id)a clickedButtonAtIndex:(NSInteger)i;
- (void)alertView:(id)a didDismissWithButtonIndex:(NSInteger)i;
- (void)appendData:(id)d;
- (void)setArray:(id)a;
- (BOOL)application:(id)a didFinishLaunchingWithOptions:(id)o;
- (BOOL)application:(id)a willFinishLaunchingWithOptions:(id)o;
- (void)applicationDidBecomeActive:(id)a;
- (void)applicationDidFinishLaunching:(id)a;
- (NSComparisonResult)caseInsensitiveCompare:(id)s;
- (id)componentsJoinedByString:(id)s;
- (BOOL)createDirectoryAtPath:(id)p withIntermediateDirectories:(BOOL)i attributes:(id)a error:(id *)e;
- (id)initWithObjects:(const id *)o count:(NSUInteger)n;
- (id)initWithObjects:(const id *)o forKeys:(const id *)k count:(NSUInteger)n;
- (id)lowercaseString;
- (id)pathExtension;
- (id)pathForResource:(id)r ofType:(id)t;
- (id)scheme;
- (id)stringByAppendingFormat:(id)f, ...;
- (id)stringByTrimmingCharactersInSet:(id)s;
- (CGPoint)convertPoint:(CGPoint)p fromView:(id)v;
- (CGPoint)convertPoint:(CGPoint)p toView:(id)v;
- (CGRect)convertRect:(CGRect)r fromView:(id)v;
- (CGRect)convertRect:(CGRect)r toView:(id)v;
- (NSRange)rangeOfString:(id)s;
- (NSRange)rangeOfString:(id)s options:(NSUInteger)o;
- (NSRange)rangeOfCharacterFromSet:(id)s;
- (NSRange)rangeValue;
- (NSComparisonResult)compare:(id)o;
- (NSComparisonResult)compare:(id)o options:(NSUInteger)opt;
- (NSComparisonResult)compare:(id)o options:(NSUInteger)opt range:(NSRange)r;
- (void)setString:(id)s;
- (id)substringWithRange:(NSRange)r;
- (const char *)cStringUsingEncoding:(NSUInteger)e;
- (double)doubleValue;
- (float)floatValue;
- (long long)longLongValue;
- (unsigned long long)unsignedLongLongValue;
- (int)intValue;
- (BOOL)boolValue;
- (NSInteger)integerValue;
- (NSUInteger)unsignedIntegerValue;
- (unsigned)unsignedIntValue;
- (const char *)objCType;
- (const char *)UTF8String;
- (NSUInteger)length;
- (NSUInteger)count;
- (double)timeIntervalSinceReferenceDate;
- (double)timeIntervalSinceNow;
- (double)timeIntervalSince1970;
- (CGRect)CGRectValue;
- (CGPoint)CGPointValue;
- (CGSize)CGSizeValue;
- (CGRect)bounds;
- (CGRect)frame;
- (CGPoint)center;
- (CGFloat)scale;
- (id)objectForKey:(id)k;
- (void)setObject:(id)o forKey:(id)k;
- (id)objectAtIndex:(NSUInteger)i;
- (void)addObject:(id)o;
- (BOOL)isEqualToString:(id)s;
- (id)stringByAppendingString:(id)s;
- (id)stringByAppendingPathComponent:(id)s;
- (id)stringByAppendingPathExtension:(id)s;
- (id)stringByDeletingLastPathComponent;
- (id)lastPathComponent;
- (id)stringByReplacingOccurrencesOfString:(id)a withString:(id)b;
- (id)componentsSeparatedByString:(id)s;
- (id)substringToIndex:(NSUInteger)i;
- (id)substringFromIndex:(NSUInteger)i;
- (id)stringByRemovingPercentEncoding;
- (BOOL)hasPrefix:(id)p;
- (BOOL)hasSuffix:(id)p;
- (unichar)characterAtIndex:(NSUInteger)i;
- (void)getCharacters:(unichar *)b range:(NSRange)r;
- (id)pathComponents;
- (id)path;
- (id)absoluteString;
- (const void *)bytes;
- (BOOL)writeToFile:(id)p atomically:(BOOL)a;
- (void)appendString:(id)s;
- (void)appendFormat:(id)f, ...;
- (id)allKeys;
- (id)allValues;
- (id)lastObject;
- (void)removeObjectAtIndex:(NSUInteger)i;
- (void)removeObjectIdenticalTo:(id)o;
- (void)insertObject:(id)o atIndex:(NSUInteger)i;
- (BOOL)containsObject:(id)o;
- (void)removeObject:(id)o;
- (void)removeLastObject;
- (void)removeObjectForKey:(id)k;
- (void)setObject:(id)o forKeyedSubscript:(id)k;
- (void)removeAllObjects;
- (void)addEntriesFromDictionary:(id)d;
- (void)addObjectsFromArray:(id)a;
- (BOOL)characterIsMember:(unichar)c;
- (void)sortUsingFunction:(NSInteger (*)(id, id, void *))f context:(void *)c;
- (void)sortUsingSelector:(SEL)s;
- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)st objects:(id *)b count:(NSUInteger)n;
- (id)initWithArray:(id)a;
- (id)stringValue;
- (id)nextObject;
- (void)invalidate;
- (void)schedule;
- (void)fire;
- (void)addTimer:(id)t forMode:(id)m;
- (id)dataUsingEncoding:(NSUInteger)e;
- (id)mutableCopy;
- (void)replaceObjectAtIndex:(NSUInteger)i withObject:(id)o;
- (NSUInteger)indexOfObject:(id)o;
- (NSUInteger)indexOfObjectIdenticalTo:(id)o;
@end

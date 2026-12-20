// Runtime + Foundation smoke test (run with airwasm/objc/tests/run.sh)
#include "fw.h"
void NSLog(id fmt, ...);
@interface Counter : NSObject { int _n; id _name; } - (int)bump:(int)by; @property (nonatomic, retain) id name; @end
@implementation Counter
@synthesize name = _name;
- (int)bump:(int)by { _n += by; return _n; }
- (void)dealloc { NSLog(@"Counter %@ dealloc at %d", _name, _n); [_name release]; [super dealloc]; }
@end
@interface Counter (Extra) - (int)twice; @end
@implementation Counter (Extra) - (int)twice { return [self bump:0] * 2; } @end
static int dead;
@interface Tracker : NSObject @end
@implementation Tracker - (void)dealloc { dead++; [super dealloc]; } @end

int test_main(void) {
  NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
  Counter *c = [[Counter alloc] init];
  c.name = @"first";
  [c bump:3]; [c bump:4];
  NSLog(@"bump=%d twice=%d name=%@ cls=%s", [c bump:0], [c twice], c.name, class_getName([c class]));
  id s = [NSString stringWithFormat:@"%@-%d-%.2f-%s-%x", @"a", 42, 3.14159, "cstr", 255];
  NSLog(@"fmt: %@ len=%u", s, (unsigned)[s length]);
  id parts = [@"a/b//c" componentsSeparatedByString:@"/"];
  NSLog(@"split count=%u last=%@ joined=%@", (unsigned)[parts count], [parts lastObject], [parts componentsJoinedByString:@"|"]);
  NSMutableDictionary *d = [NSMutableDictionary dictionary];
  for (int i = 0; i < 100; i++) [d setObject:[NSNumber numberWithInt:i * i] forKey:[NSString stringWithFormat:@"k%d", i]];
  NSLog(@"dict count=%u k7=%@ k99=%@", (unsigned)[d count], [d objectForKey:@"k7"], [d objectForKey:[NSString stringWithUTF8String:"k99"]]);
  int sum = 0; for (id k in d) sum += [[d objectForKey:k] intValue];
  NSLog(@"sum=%d", sum);
  NSLog(@"path: %@ %@ %@", [@"/var/app/foo.swf" lastPathComponent], [@"/var/app/foo.swf" pathExtension], [@"/var/app/foo.swf" stringByDeletingLastPathComponent]);
  NSLog(@"utf8: %s eq=%d hasPrefix=%d", [[NSString stringWithUTF8String:"h\xc3\xa9llo"] UTF8String], [@"abc" isEqualToString:[NSString stringWithUTF8String:"abc"]], [@"abcdef" hasPrefix:@"abc"]);
  for (int i = 0; i < 10; i++) [[[Tracker alloc] init] autorelease];
  [pool release];
  NSLog(@"trackers dead=%d", dead);
  [c release];
  void (^blk)(int) = ^(int x) { NSLog(@"block got %d", x); };
  void (^h)(int) = (void (^)(int))_Block_copy(blk); h(7); _Block_release(h);
  return 0;
}

// movie: swf=11.8 size=320:240 fps=30
// SharedObject rules as in the browser Flash Player: flush() "flushed" under the site's 100 KB,
// "pending" over it (the page answers no: netStatus SharedObject.Flush.Failed), localPath "/" allowed, a
// localPath that is not part of the SWF's path, a bad name and secure=true on http all throw #2134.
import flash.net.SharedObject;

class Main {
  static var keep:SharedObject;

  static function err(f:Void->Void):Int {
    try {
      f();
    } catch (e:Dynamic) {
      try {
        return e.errorID;
      } catch (x:Dynamic) {
        return -1;
      }
    }
    return 0;
  }

  static function main() {
    T.start();
    T.guard(function() {
      var a = SharedObject.getLocal("so_rules_a");
      a.data.n = 42;
      T.check(a.flush() == "flushed", 1);
      var b = SharedObject.getLocal("so_rules_b", "/");
      b.data.s = "x";
      T.check(b.flush() == "flushed", 2);
      T.check(err(function() {
        SharedObject.getLocal("so_rules_c", "/not/this/path");
      }) == 2134, 3);
      T.check(err(function() {
        SharedObject.getLocal("bad name");
      }) == 2134, 4);
      T.check(err(function() {
        SharedObject.getLocal("so_rules_d", null, true);
      }) == 2134, 5);
      T.check(SharedObject.getLocal("so_rules_a").data.n == 42, 6);
      var big = SharedObject.getLocal("so_rules_big");
      keep = big;
      var buf = new StringBuf();
      for (i in 0...15000)
        buf.add("0123456789");
      big.data.s = buf.toString();
      big.addEventListener(flash.events.NetStatusEvent.NET_STATUS, function(e:flash.events.NetStatusEvent) {
        T.check(e.info.code == "SharedObject.Flush.Failed" && e.info.level == "error", 8);
        T.pass();
      });
      T.check(big.flush() == "pending", 7);
    });
  }
}

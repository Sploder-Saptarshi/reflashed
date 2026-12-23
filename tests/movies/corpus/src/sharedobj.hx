// movie: swf=11.8 size=320:240 fps=30
import flash.net.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var so = SharedObject.getLocal("corpus13", "/");
      so.data.n = 42;
      so.data.s = "héllo";
      so.data.arr = [1, 2, 3];
      so.data.d = new Date(2020, 0, 1, 0, 0, 0);
      var r = so.flush();
      T.check(r == SharedObjectFlushStatus.FLUSHED || r == SharedObjectFlushStatus.PENDING, 1);
      var so2 = SharedObject.getLocal("corpus13", "/");
      T.check(so2.data.n == 42 && so2.data.s == "héllo" && so2.data.arr.length == 3, 2);
      T.check(so2.size > 10, 3);
      so2.clear();
      T.check(so2.data.n == null, 4);
      T.pass();
    });
  }
}

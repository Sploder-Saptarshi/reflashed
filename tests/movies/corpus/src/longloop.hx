// movie: swf=11.8 size=320:240 fps=30
import flash.utils.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var s = 0;
      for (i in 0...2000000)
        s = (s + i * 3) & 0xffffff;
      T.check(s != 0, 1);
      var d = new ByteArray();
      for (i in 0...200000)
        d.writeByte(i & 0x3f);
      T.check(d.length == 200000, 2);
      var a:Array<Int> = [];
      for (i in 0...100000)
        a.push(i ^ 5);
      var t = 0;
      for (x in a)
        t += x;
      T.check(t > 0, 3);
      var str = "";
      for (i in 0...20000)
        str += String.fromCharCode(65 + i % 26);
      T.check(str.length == 20000, 4);
      var o:Dynamic = {};
      for (i in 0...50000)
        Reflect.setField(o, "k" + (i % 1000), i);
      T.check(Reflect.field(o, "k5") == 49005, 5);
      T.pass();
    });
  }
}

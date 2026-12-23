// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var s = new BitmapData(32, 32, false, 0);
      for (y in 0...32)
        for (x in 0...32)
          s.setPixel(x, y, (x * 8) << 16);
      var t = new BitmapData(32, 32, false, 0x000000);
      var n = t.threshold(s, s.rect, new Point(), ">=", 0x80 << 16, 0xff00ff00, 0xff0000, true);
      T.check(n == 16 * 32, 1);
      T.check(t.getPixel(31, 0) == 0x00ff00 && t.getPixel(0, 0) == 0, 2);
      var r = [];
      var g = [];
      var b = [];
      for (i in 0...256) {
        r.push(255 - i << 16);
        g.push(0);
        b.push(0);
      }
      var p = new BitmapData(32, 32, false, 0);
      p.paletteMap(s, s.rect, new Point(), r, null, null, null);
      T.check(p.getPixel(0, 0) == 0xff0000, 3);
      var h = s.histogram();
      T.check(h.length == 4 && h[0].length == 256, 4);
      T.check(s.compare(s.clone()) == 0, 5);
      var s2 = s.clone();
      s2.setPixel(3, 3, 0x123456);
      var cmp:Dynamic = s.compare(s2);
      T.check(Std.isOfType(cmp, BitmapData), 6);
      var rr = s.getColorBoundsRect(0xff0000, 0xf80000, true);
      T.check(rr.width > 0, 7);
      T.pass();
    });
  }
}

// movie: swf=11 size=400:400 fps=24 defs=fdb
import flash.display.*;
import flash.geom.*;
import flash.filters.*;

class Main {
  static function go(n:String, m:Array<Dynamic>, transparent:Bool) {
    var f = new ColorMatrixFilter(cast m);
    var b = new BitmapData(7, 9, transparent, 0);
    var r = 12345;
    for (i in 0...63) {
      r = (r * 1103515245 + 12345) & 0x7fffffff;
      var c = (r >> 7) & 0xffffff;
      r = (r * 1103515245 + 12345) & 0x7fffffff;
      if (i % 5 != 1 && (i < 40 || i > 47)) b.setPixel32(i % 7, Std.int(i / 7), (((r >> 9) & 255) << 24) | c);
    }
    var a = b.clone();
    b.applyFilter(b, b.rect, new Point(), f);
    trace("== " + n + " " + transparent);
    for (y in 0...9) {
      var s = "";
      for (x in 0...8)
        s += StringTools.hex(a.getPixel32(x, y), 8) + ">" + StringTools.hex(b.getPixel32(x, y), 8) + " ";
      trace(s);
    }
  }

  static function main() {
    for (t in [true, false]) {
      go("id", [1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0], t);
      go("alpha.5", [1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0.5, 0], t);
      go("alpha.37", [1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0.37, 0], t);
      go("almost", [1, 0, 0, 0, 0.3, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0], t);
      go("gray", [
        0.3086, 0.6094, 0.0820, 0, 0, 0.3086, 0.6094, 0.0820, 0, 0, 0.3086, 0.6094, 0.0820, 0, 0, 0, 0, 0,
        1, 0
      ], t);
      go("bright", [1, 0, 0, 0, 50, 0, 1, 0, 0, 50, 0, 0, 1, 0, 50, 0, 0, 0, 1, 0], t);
      go("mix", [
        0.7, -0.3, 0.2, 0.1, 10, 0.33, 1.4, -0.5, 0, -20, 0, 0.123, 0.9, 0.05, 3, 0.1, 0, 0.2, 0.7, 5
      ], t);
      var z = 0;
      go("zeros", [
        0.7, -0.3, 0.2, 0.1, 100, 0.33, 1.4, -0.5, 0, 30.6, 0, 0.123, 0.9, 0.05, 3, 0.1, 0, 0.2, 0.7, 155
      ], t);
      go("holey", [1, 0, 0, 0, Math.NaN, 0, 1, 0, 0, 30.6, 0, 0, 0.9, Math.NaN, 3, 0, 0, 0, 1, 1], t);
      go("big", [
        20, -3, 0.2, 0.1, 10, 0.33, 1.4, -0.5, 0, -20, 0, 0.123, 0.9, 0.05, 3, 0.1, 0, 0.2, 0.7, 5
      ], t);
    }
  }
}

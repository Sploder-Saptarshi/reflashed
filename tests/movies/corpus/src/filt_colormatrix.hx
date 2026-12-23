// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.filters.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var s = T.rect(0xff0000, 0, 0, 50, 50);
      s.filters = [
        new ColorMatrixFilter([0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0])
      ]; // swap R/B
      var bd = new BitmapData(50, 50, false, 0);
      bd.draw(s);
      T.check(bd.getPixel(10, 10) == 0x0000ff, 1);
      var s2 = T.rect(0x808080, 0, 0, 50, 50);
      s2.transform.colorTransform = new ColorTransform(1, 0.5, 1, 1, 0, 0, 0, 0);
      var b2 = new BitmapData(50, 50, false, 0);
      b2.draw(s2, null, new ColorTransform(1, 0.5, 1, 1, 0, 0, 0, 0));
      T.check(T.near(b2.getPixel(5, 5), 0x804080, 4), 2);
      var cm = new ColorMatrixFilter([
        0.3, 0.59, 0.11, 0, 0, 0.3, 0.59, 0.11, 0, 0, 0.3, 0.59, 0.11, 0, 0, 0, 0, 0, 1, 0
      ]);
      var b3 = new BitmapData(50, 50, false, 0xff8000);
      b3.applyFilter(b3, b3.rect, new Point(), cm);
      var p = b3.getPixel(1, 1);
      T.check(((p >> 16) & 255) == (p & 255) && (p & 255) > 100, 3);
      T.pass();
    });
  }
}

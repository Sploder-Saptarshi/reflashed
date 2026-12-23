// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.filters.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var s = T.rect(0xffffff, 40, 40, 20, 20);
      s.filters = [new BlurFilter(10, 10, 2)];
      flash.Lib.current.addChild(s);
      var bd = new BitmapData(100, 100, false, 0);
      bd.draw(s);
      T.check(bd.getPixel(36, 50) > 0x101010, 1); // blurred outside the 40..60 rect
      T.check(bd.getPixel(50, 50) > 0x808080, 2);
      T.check(bd.getPixel(5, 5) == 0, 3);
      var b2 = new BitmapData(100, 100, false, 0);
      s.filters = [new BlurFilter(0, 0, 1)];
      b2.draw(s);
      T.check(b2.getPixel(36, 50) == 0, 4);
      T.pass();
    });
  }
}

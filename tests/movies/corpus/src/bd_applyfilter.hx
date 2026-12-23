// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.filters.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var s = new BitmapData(64, 64, true, 0);
      s.fillRect(new Rectangle(24, 24, 16, 16), 0xffff0000);
      var o = new BitmapData(64, 64, true, 0);
      o.applyFilter(s, s.rect, new Point(), new BlurFilter(8, 8, 3));
      T.check((o.getPixel32(20, 32) >>> 24) > 5, 1);
      o.applyFilter(s, s.rect, new Point(), new DropShadowFilter(6, 45, 0, 1, 4, 4));
      T.check((o.getPixel32(44, 44) >>> 24) > 20, 2);
      var gl = new BitmapData(64, 64, true, 0);
      gl.applyFilter(s, s.rect, new Point(), new GlowFilter(0xff00, 1, 6, 6, 2));
      T.check(gl.getColorBoundsRect(0xff000000, 0, false).width > 18, 3);
      var big = new BitmapData(512, 512, true, 0xff808080);
      var ob = new BitmapData(512, 512, true, 0);
      ob.applyFilter(big, big.rect, new Point(), new BlurFilter(32, 32, 3));
      T.check(ob.getPixel(100, 100) == 0x808080, 4);
      T.check(s.generateFilterRect(s.rect, new BlurFilter(8, 8, 3)).width > 64, 5);
      T.pass();
    });
  }
}

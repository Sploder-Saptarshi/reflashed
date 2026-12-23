// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.filters.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var bd = new BitmapData(120, 120, true, 0);
      var s = T.rect(0xff0000, 40, 40, 30, 30);
      s.filters = [new DropShadowFilter(8, 45, 0x0000ff, 1, 2, 2, 1, 2)];
      bd.draw(s);
      for (p in [[66, 76], [72, 72], [68, 68], [60, 60], [50, 50]])
        T.d(bd.getPixel32(p[0], p[1]));
      T.check(T.i(bd.getPixel32(72, 72) >>> 24) > 100 && T.i(bd.getPixel32(72, 72) & 0xffffff) == 0x0000ff,
        1); // shadow below/right
      T.check(bd.getPixel(50, 50) == 0xff0000, 2);
      var g = new BitmapData(120, 120, true, 0);
      var s2 = T.rect(0x000000, 40, 40, 30, 30);
      s2.filters = [new GlowFilter(0x00ff00, 1, 8, 8, 4, 2)];
      g.draw(s2);
      for (xx in [38, 36, 34, 32, 30, 26])
        T.d(g.getPixel32(xx, 55));
      T.check((g.getPixel32(36, 55) >>> 24) > 100, 3);
      var h = new BitmapData(120, 120, true, 0);
      var s3 = T.rect(0x808080, 40, 40, 30, 30);
      s3.filters = [
        new BevelFilter(4, 45, 0xffffff, 1, 0x000000, 1, 4, 4, 1, 2),
        new GradientGlowFilter(0, 45, [0xff0000, 0x0000ff], [0, 1], [0, 255], 6, 6, 1, 2),
        new GradientBevelFilter(4, 45, [0xffffff, 0x808080, 0], [1, 0, 1], [0, 128, 255], 4, 4, 1, 2)
      ];
      h.draw(s3);
      var hb = h.getColorBoundsRect(0xff000000, 0, false);
      T.d(hb.x);
      T.d(hb.width);
      T.d(hb.height);
      T.d(h.getPixel(41, 55));
      T.d(h.getPixel(55, 41));
      T.d(h.getPixel(68, 55));
      T.d(h.getPixel(55, 55));
      T.check(hb.width >= 30 && T.i(h.getPixel(41, 55)) != 0x808080, 4);
      T.pass();
    });
  }
}

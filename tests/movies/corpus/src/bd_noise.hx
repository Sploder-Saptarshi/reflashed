// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var bd = new BitmapData(64, 64, false, 0);
      bd.perlinNoise(16, 16, 3, 42, true, true, 7, false,
        [new Point(1, 1), new Point(2, 2), new Point(3, 3)]);
      var seen = new Map<Int, Bool>();
      for (i in 0...200)
        seen.set(bd.getPixel(i % 64, i % 61), true);
      var n = 0;
      for (k in seen.keys())
        n++;
      T.check(n > 20, 1);
      var b2 = new BitmapData(64, 64, true, 0);
      b2.noise(1234, 0, 255, 7, true);
      T.check(b2.getColorBoundsRect(0xff000000, 0xff000000, true).width == 64, 2);
      var b3 = new BitmapData(32, 32, false, 0);
      b3.perlinNoise(8, 8, 2, 7, false, false, 1, true);
      var gray = b3.getPixel(5, 5);
      T.check(((gray >> 8) & 255) == (gray & 255), 3);
      var b4 = new BitmapData(32, 32, false, 0xff0000);
      var src = new BitmapData(32, 32, false, 0x0000ff);
      var seed = 0;
      for (i in 0...20)
        seed = b4.pixelDissolve(src, src.rect, new Point(), seed, 100, 0x00ff00);
      T.check(b4.getPixel(0, 0) != 0, 4);
      T.pass();
    });
  }
}

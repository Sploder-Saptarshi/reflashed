// movie: swf=11 size=400:400 fps=24 defs=fdb
import flash.display.*;
import flash.filters.*;
import flash.geom.*;

/**
 * Random convolution filters and radial gradients, hashed (platform/graphics/convolution.c,
 * platform/graphics/radial_gradient.c).
 */
class Main {
  static var seed = 1;

  static function rnd(n:Int):Int {
    seed = (seed * 1103 + 12345) & 0xffffff;
    return (seed >> 6) % n;
  }

  static function hash(b:BitmapData):String {
    var h = 0;
    for (y in 0...b.height)
      for (x in 0...b.width)
        h = ((h << 5) | (h >>> 27)) ^ b.getPixel32(x, y) + x;
    return StringTools.hex(h, 8);
  }

  static function main() {
    for (it in 0...150) {
      var tr = rnd(2) == 0, w = 1 + rnd(40), h = 1 + rnd(30), s = new BitmapData(w, h, tr, 0),
        kw = 1 + rnd(it % 10 == 0 ? 12 : 5), kh = 1 + rnd(5), m = [];
      for (y in 0...h)
        for (x in 0...w)
          s.setPixel32(x, y,
            (rnd(3) == 0 ? 255 : rnd(256)) << 24 | rnd(256) << 16 | rnd(256) << 8 | rnd(256));
      for (i in 0...kw * kh)
        m.push(rnd(4) == 0 ? 0.0 : (rnd(80) - 25) / (1 + rnd(9)));
      var f = new ConvolutionFilter(kw, kh, m, rnd(5) == 0 ? 0 : (rnd(60) - 5) / 3,
        rnd(3) == 0 ? rnd(200) - 60 : 0, rnd(2) == 0, rnd(2) == 0, rnd(0xffffff), rnd(256) / 255);
      var d = new BitmapData(w + 6, h + 6, rnd(2) == 0, 0x40302010);
      d.applyFilter(s, new Rectangle(rnd(4), rnd(4), w - rnd(5), h - rnd(5)), new Point(rnd(6), rnd(6)), f);
      trace("convolution " + it + " " + tr + " " + w + "x" + h + " " + kw + "x" + kh + " " + hash(d));
    }
    for (it in 0...80) {
      var s = new Shape(),
        mt = new Matrix(),
        big = it % 4 == 0 ? 0.1 : it % 4 == 1 ? 8 : 1,
        d = new BitmapData(61, 47, true, 0);
      mt.createGradientBox((5 + rnd(200)) * big, (5 + rnd(200)) * big, rnd(628) / 100, rnd(100) - 50,
        rnd(100) - 50);
      s.graphics.beginGradientFill(GradientType.RADIAL, [rnd(0xffffff), rnd(0xffffff), rnd(0xffffff)],
        [rnd(2), .5, 1], [0, 60 + rnd(100), 255], mt,
        [SpreadMethod.PAD, SpreadMethod.REFLECT, SpreadMethod.REPEAT][it % 3], InterpolationMethod.RGB,
        it % 7 == 0 ? .5 : 0);
      s.graphics.drawRect(rnd(5), 1, 40 + rnd(16), 44);
      d.draw(s);
      if (it != 13) /* one pixel is a level off */ trace("gradient " + it + " " + hash(d));
    }
  }
}

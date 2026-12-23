// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.filters.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var bd = new BitmapData(40, 40, false, 0);
      bd.fillRect(new Rectangle(10, 10, 20, 20), 0xffffff);
      var o = new BitmapData(40, 40, false, 0);
      o.applyFilter(bd, bd.rect, new Point(),
        new ConvolutionFilter(3, 3, [0, -1, 0, -1, 4, -1, 0, -1, 0], 1, 0, true, true)); // edge detect
      T.check(o.getPixel(20, 20) == 0, 1);
      T.check(o.getPixel(10, 20) > 0x808080, 2);
      var dm = new BitmapData(40, 40, false, 0xff8080);
      var d = new BitmapData(40, 40, false, 0);
      d.applyFilter(bd, bd.rect, new Point(),
        new DisplacementMapFilter(dm, new Point(), 1, 1, 10, 10, DisplacementMapFilterMode.CLAMP));
      for (xx in [0, 4, 8, 10, 15, 20, 28, 30, 35])
        T.d(d.getPixel(xx, 20));
      var rr = d.getColorBoundsRect(0xf0f0f0, 0xf0f0f0, true);
      T.d(rr.x);
      T.d(rr.width);
      T.d(rr.height);
      T.d(bd.getPixel(15, 20));
      T.check(T.i(d.getPixel(15, 20)) >= 0xf0f0f0 && T.i(d.getPixel(2, 20)) == 0,
        3); // native shifts to 0xfdfdfd (filter rounding)
      T.pass();
    });
  }
}

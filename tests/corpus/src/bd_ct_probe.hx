// movie: swf=11.8 size=320:240 fps=30
// probe (not a pass/fail test): which BitmapData.draw + ColorTransform variants give alpha 0x7f; always
// reports pass, values go to T.d / T.log
import flash.display.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var vals = [];
      function pr(d:BitmapData, x:Int, y:Int) {
        var q = T.i(d.getPixel32(x, y));
        vals.push(StringTools.hex(q, 8));
        T.d(q >>> 24);
        T.d(q & 0xffffff);
      }
      var sp = T.rect(0x00ff00, 0, 0, 10, 10);
      var half = new ColorTransform(1, 1, 1, 0.5);
      var mt = new Matrix();
      mt.rotate(Math.PI / 4);
      mt.translate(50, 50);
      var a = new BitmapData(100, 100, true, 0);
      a.draw(sp, null, half);
      pr(a, 5, 5);
      var b = new BitmapData(100, 100, true, 0);
      b.draw(sp, mt, half);
      pr(b, 50, 57);
      var c = new BitmapData(100, 100, true, 0);
      c.draw(sp, mt, half, BlendMode.NORMAL, null, true);
      pr(c, 50, 57);
      var d = new BitmapData(100, 100, true, 0);
      d.draw(sp, mt, half, BlendMode.NORMAL, new Rectangle(0, 0, 100, 60), true);
      pr(d, 50, 57);
      var e = new BitmapData(100, 100, true, 0);
      sp.alpha = 0.5;
      e.draw(sp);
      pr(e, 5, 5);
      sp.alpha = 1;
      var f = new BitmapData(100, 100, true, 0);
      f.draw(sp, null, new ColorTransform(0.5, 0.5, 0.5, 1));
      pr(f, 5, 5);
      var g = new BitmapData(100, 100, false, 0xffffff);
      g.draw(sp, null, half);
      pr(g, 5, 5);
      var h = new BitmapData(100, 100, true, 0);
      h.draw(sp, mt, null, null, null, true);
      pr(h, 50, 57);
      var i = new BitmapData(100, 100, true, 0);
      i.draw(sp, new Matrix(), half);
      pr(i, 5, 5);
      var j = new BitmapData(100, 100, true, 0);
      j.draw(sp, null, new ColorTransform(1, 1, 1, 0.5, 10, 10, 10, 0));
      pr(j, 5, 5);
      T.log("probe " + vals.join(" "));
      T.pass();
    });
  }
}

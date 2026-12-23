// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var a = new BitmapData(64, 64, false, 0xff0000);
      var b = new BitmapData(64, 64, true, 0);
      b.copyPixels(a, new Rectangle(0, 0, 32, 32), new Point(16, 16));
      T.check(T.i(b.getPixel32(20, 20)) == 0xffff0000 && T.i(b.getPixel32(5, 5)) == 0, 1);
      var c = new BitmapData(64, 64, false, 0);
      c.copyChannel(a, a.rect, new Point(), BitmapDataChannel.RED, BitmapDataChannel.BLUE);
      T.check(T.i(c.getPixel(1, 1)) == 0x0000ff, 2);
      var m = new BitmapData(8, 8, false, 0x000000);
      m.merge(new BitmapData(8, 8, false, 0xff0000), m.rect, new Point(), 128, 128, 128, 128);
      T.check(Std.int(T.i(m.getPixel(1, 1)) >> 16) > 100, 3);
      var f = new BitmapData(20, 20, false, 0);
      f.fillRect(new Rectangle(5, 5, 10, 10), 0xffffff);
      f.floodFill(0, 0, 0x00ff00);
      T.check(T.i(f.getPixel(1, 1)) == 0x00ff00 && T.i(f.getPixel(10, 10)) == 0xffffff, 4);
      var ct = new BitmapData(4, 4, false, 0x808080);
      ct.colorTransform(ct.rect, new ColorTransform(0, 0, 0, 1, 255, 0, 0, 0));
      T.check(T.i(ct.getPixel(0, 0)) == 0xff0000, 5);
      var sc = new BitmapData(10, 10, false, 0);
      sc.setPixel(0, 0, 0xffffff);
      sc.scroll(3, 4);
      T.check(T.i(sc.getPixel(3, 4)) == 0xffffff, 6);
      var d = new BitmapData(100, 100, true, 0);
      var sp = T.rect(0x00ff00, 0, 0, 10, 10);
      var mt = new Matrix();
      mt.rotate(Math.PI / 4);
      mt.translate(50, 50);
      d.draw(sp, mt, new ColorTransform(1, 1, 1, 0.5), BlendMode.NORMAL, new Rectangle(0, 0, 100, 60), true);
      var px = T.i(d.getPixel32(50, 57));
      T.log("px7="
        + StringTools.hex(px, 8)
        + " "
        + StringTools.hex(T.i(d.getPixel32(50, 52)), 8)
        + " "
        + StringTools.hex(T.i(d.getPixel32(50, 60)), 8));
      for (p in [[50, 57], [50, 52], [50, 60], [50, 54]]) {
        var q = T.i(d.getPixel32(p[0], p[1]));
        T.d(q >>> 24);
        T.d(q & 0xffffff);
      }
      T.check((px >>> 24) > 100 && (px >>> 24) < 160, 7);
      T.check(d.getColorBoundsRect(0xff000000, 0, false).height > 5, 8);
      var l = new BitmapData(16, 16, false, 0);
      l.lock();
      l.setPixel(1, 1, 0xabcdef);
      l.unlock();
      T.check(T.i(l.getPixel(1, 1)) == 0xabcdef, 9);
      T.check(d.clone().compare(d) == 0, 10);
      T.check(l.hitTest(new Point(), 1, new Rectangle(0, 0, 4, 4)), 11);
      var cl = a.clone();
      a.dispose();
      T.check(T.i(cl.getPixel(0, 0)) == 0xff0000, 12);
      T.pass();
    });
  }
}

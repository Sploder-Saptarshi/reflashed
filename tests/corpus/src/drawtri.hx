// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var tex = new BitmapData(16, 16, false, 0x00ff00);
      var s = new Sprite();
      var g = s.graphics;
      g.beginBitmapFill(tex, null, true, true);
      var vs = new flash.Vector<Float>();
      for (f in [10., 10., 90., 10., 10., 90., 90., 90.])
        vs.push(f);
      var ix = new flash.Vector<Int>();
      for (i in [0, 1, 2, 1, 3, 2])
        ix.push(i);
      var uv = new flash.Vector<Float>();
      for (f in [0., 0., 1., 0., 0., 1., 1., 1.])
        uv.push(f);
      g.drawTriangles(vs, ix, uv);
      g.endFill();
      var bd = new BitmapData(100, 100, true, 0);
      bd.draw(s);
      T.check(T.i(bd.getPixel32(50, 50)) == 0xff00ff00, 1);
      T.check(T.i(bd.getPixel32(5, 5)) == 0, 2);
      var s2 = new Sprite();
      s2.graphics.beginFill(0xff0000);
      var uvt = new flash.Vector<Float>();
      for (f in [0., 0., 1., 1., 0., 1., 0., 1., 1., 1., 1., 1.])
        uvt.push(f);
      s2.graphics.drawTriangles(vs, ix, null, TriangleCulling.NEGATIVE);
      s2.graphics.endFill();
      var b2 = new BitmapData(100, 100, true, 0);
      b2.draw(s2);
      var area = b2.getColorBoundsRect(0xff000000, 0xff000000, true);
      T.check(area.width == 0 || area.width > 50, 3);
      var s3 = new Sprite();
      s3.graphics.beginBitmapFill(tex);
      s3.graphics.drawTriangles(vs, ix, uvt);
      T.pass();
    });
  }
}

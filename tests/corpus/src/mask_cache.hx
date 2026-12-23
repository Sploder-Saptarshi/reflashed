// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var c = new Sprite();
      var s = T.rect(0xff0000, 0, 0, 100, 100);
      var m = T.rect(0, 20, 20, 40, 40);
      c.addChild(s);
      c.addChild(m);
      s.mask = m;
      flash.Lib.current.addChild(c);
      var bd = new BitmapData(100, 100, true, 0);
      bd.draw(c);
      T.check(T.i(bd.getPixel32(30, 30)) == 0xffff0000, 1);
      T.check(T.i(bd.getPixel32(70, 70)) == 0, 2);
      // cacheAsBitmap with alpha mask
      var s2 = T.rect(0x00ff00, 0, 0, 100, 100);
      var m2 = new Sprite();
      m2.graphics.beginFill(0, 1);
      m2.graphics.drawCircle(50, 50, 30);
      m2.graphics.endFill();
      s2.cacheAsBitmap = true;
      m2.cacheAsBitmap = true;
      s2.mask = m2;
      var c2 = new Sprite();
      c2.addChild(s2);
      c2.addChild(m2);
      flash.Lib.current.addChild(c2);
      var b2 = new BitmapData(100, 100, true, 0);
      b2.draw(c2);
      T.check(T.i(b2.getPixel32(50, 50)) >>> 24 == 255, 3);
      T.check(T.i(b2.getPixel32(5, 5)) == 0, 4);
      // scrollRect + opaqueBackground
      var s3 = T.rect(0x0000ff, 0, 0, 100, 100);
      s3.scrollRect = new Rectangle(10, 10, 30, 30);
      s3.opaqueBackground = 0xff00ff;
      s3.cacheAsBitmap = true;
      var b3 = new BitmapData(50, 50, true, 0);
      b3.draw(s3);
      T.check(T.i(b3.getPixel32(5, 5)) == 0xff0000ff, 5);
      T.check(T.i(b3.getPixel32(40, 40)) == 0, 6);

      T.pass();
    });
  }
}

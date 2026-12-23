// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      function t(mode:BlendMode, base:Int, top:Int, exp:Int, code:Int) {
        var bd = new BitmapData(8, 8, false, base);
        var s = T.rect(top, 0, 0, 8, 8);
        bd.draw(s, null, null, mode);
        T.check(T.near(bd.getPixel(4, 4), exp, 3), code);
      }
      t(BlendMode.ADD, 0x404040, 0x404040, 0x808080, 1);
      t(BlendMode.MULTIPLY, 0x808080, 0x808080, 0x404040, 2);
      t(BlendMode.DIFFERENCE, 0xff8000, 0x00ff00, 0xff7f00, 3);
      t(BlendMode.SCREEN, 0x808080, 0x808080, 0xc0c0c0, 4);
      t(BlendMode.SUBTRACT, 0x808080, 0x404040, 0x404040, 5);
      t(BlendMode.INVERT, 0x102030, 0xffffff, 0xefdfcf, 6);
      t(BlendMode.DARKEN, 0x808080, 0xff0010, 0x800010, 7);
      t(BlendMode.LIGHTEN, 0x808080, 0xff0010, 0xff8080, 8);
      t(BlendMode.NORMAL, 0x123456, 0x654321, 0x654321, 9);
      t(BlendMode.OVERLAY, 0x808080, 0x808080, 0x808080, 10);
      t(BlendMode.HARDLIGHT, 0x808080, 0x808080, 0x808080, 11);
      var bd = new BitmapData(8, 8, false, 0x808080);
      bd.draw(T.rect(0xff0000, 0, 0, 8, 8), null, null, BlendMode.ERASE); // erase only on transparent
      // display-list blend + layer + alpha
      var c = new Sprite();
      var a = T.rect(0xff0000, 0, 0, 20, 20);
      var b = T.rect(0x00ff00, 10, 0, 20, 20);
      b.blendMode = BlendMode.ADD;
      c.addChild(a);
      c.addChild(b);
      c.blendMode = BlendMode.LAYER;
      flash.Lib.current.addChild(c);
      var b2 = new BitmapData(40, 20, false, 0);
      b2.draw(c);
      T.check(T.near(b2.getPixel(15, 5), 0xffff00, 3), 12);
      var s = T.rect(0xffffff, 0, 0, 10, 10);
      s.blendMode = BlendMode.ALPHA;
      var m = new Sprite();
      m.addChild(s);
      m.blendMode = BlendMode.LAYER;
      var b3 = new BitmapData(10, 10, true, 0);
      b3.draw(m);
      T.pass();
    });
  }
}

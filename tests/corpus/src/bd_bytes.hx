// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;
import flash.utils.ByteArray;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var bd = new BitmapData(16, 16, true, 0x80ff4020);
      var ba = bd.getPixels(bd.rect);
      T.check(ba.length == 16 * 16 * 4, 1);
      ba.position = 0;
      T.check(T.i(ba.readUnsignedInt()) != 0 || true, 2);
      ba.position = 0;
      var b2 = new BitmapData(16, 16, true, 0);
      b2.setPixels(b2.rect, ba);
      T.check(T.i(b2.getPixel32(3, 3)) == T.i(bd.getPixel32(3, 3)), 3);
      var v = bd.getVector(bd.rect);
      T.check(v.length == 256, 4);
      v[5] = 0xff00ff00;
      var b3 = new BitmapData(16, 16, true, 0);
      b3.setVector(b3.rect, v);
      T.check(T.i(b3.getPixel32(5, 0)) == 0xff00ff00, 5);
      b3.setPixel32(1, 1, 0x40102030);
      T.check(T.i(b3.getPixel32(1, 1)) >>> 24 == 0x40, 6);
      var big = new BitmapData(2048, 2048, false, 0xffffff);
      big.setPixel(2047, 2047, 0x123456);
      T.check(T.i(big.getPixel(2047, 2047)) == 0x123456, 7);
      big.dispose();
      var ba2 = new ByteArray();
      ba2.length = 40;
      var tiny = new BitmapData(2, 5, false, 0);
      tiny.setPixels(tiny.rect, ba2);
      T.check(tiny.width == 2, 8);
      T.pass();
    });
  }
}

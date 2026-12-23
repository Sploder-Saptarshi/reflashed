// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;
import flash.utils.ByteArray;
import flash.events.Event;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var bd = new BitmapData(32, 32, false, 0x3366cc);
      bd.fillRect(new Rectangle(0, 0, 16, 32), 0xcc3333);
      var png:ByteArray = bd.encode(bd.rect, new PNGEncoderOptions());
      T.check(png.length > 50 && png[1] == 0x50 && png[2] == 0x4e, 1);
      var jpg:ByteArray = bd.encode(bd.rect, new JPEGEncoderOptions(90));
      T.check(jpg.length > 100 && jpg[0] == 0xff && jpg[1] == 0xd8, 2);
      var n = 0;
      var l1 = new Loader();
      var l2 = new Loader();
      l1.contentLoaderInfo.addEventListener(Event.COMPLETE, function(_) {
        T.guard(function() {
          var b:Bitmap = cast l1.content;
          T.check(b.bitmapData.getPixel(4, 4) == 0xcc3333 && b.bitmapData.getPixel(28, 4) == 0x3366cc, 3);
          if (++n == 2) T.pass();
        });
      });
      l2.contentLoaderInfo.addEventListener(Event.COMPLETE, function(_) {
        T.guard(function() {
          var b:Bitmap = cast l2.content;
          T.check(T.near(b.bitmapData.getPixel(4, 4), 0xcc3333, 40) && b.bitmapData.width == 32, 4);
          if (++n == 2) T.pass();
        });
      });
      l1.contentLoaderInfo.addEventListener(flash.events.IOErrorEvent.IO_ERROR, function(_) {
        T.fail(5);
      });
      l2.contentLoaderInfo.addEventListener(flash.events.IOErrorEvent.IO_ERROR, function(_) {
        T.fail(6);
      });
      l1.loadBytes(png);
      l2.loadBytes(jpg);
    });
  }
}

// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.events.*;
import flash.utils.ByteArray;

@:file("assets/img.png") class Png extends ByteArray {}
@:file("assets/img.jpg") class Jpg extends ByteArray {}
@:file("assets/img.gif") class Gif extends ByteArray {}

class Main {
  static var n = 0;

  static function ld(b:ByteArray, code:Int) {
    var l = new Loader();
    l.contentLoaderInfo.addEventListener(Event.COMPLETE, function(_) {
      T.guard(function() {
        var bm:Bitmap = cast l.content;
        var p = bm.bitmapData.getPixel(8, 8);
        T.check(bm.bitmapData.width == 16 && ((p >> 16) & 255) > 200 && (p & 255) < 60, code);
        if (++n == 3) T.pass();
      });
    });
    l.contentLoaderInfo.addEventListener(IOErrorEvent.IO_ERROR, function(_) T.fail(code + 10));
    l.loadBytes(b);
  }

  static function main() {
    T.start();
    T.guard(function() {
      ld(new Png(), 1);
      ld(new Jpg(), 2);
      ld(new Gif(), 3);
    });
  }
}

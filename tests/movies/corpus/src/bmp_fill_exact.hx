// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;

// Bitmap fills drawn pixel for pixel (no scaling or smoothing): opaque, empty and partly transparent pixels in runs of
// all lengths, over a filled output. The expected checksum is that of AIR's own loop, which
// native/platform/graphics/row_copies.c replaces (CompositeFastBitmapSlab).
class Main {
  static var state = 1;

  static function random(n:Int):Int {
    state = state ^ (state << 13);
    state = state ^ (state >>> 17);
    state = state ^ (state << 5);
    return (state >>> 1) % n;
  }

  static function pixel():Int {
    var colour = random(0x1000000);
    return switch (random(3)) {
      case 0: 0;
      case 1: 0xff000000 | colour;
      default: random(256) << 24 | colour;
    }
  }

  static function filled(width:Int, height:Int):BitmapData {
    var bitmap = new BitmapData(width, height, true, 0);
    for (y in 0...height) {
      var x = 0;
      while (x < width) {
        var end = x + 1 + random(random(2) == 0 ? 3 : 20), value = pixel();
        while (x < end && x < width) bitmap.setPixel32(x++, y, random(4) == 0 ? pixel() : value);
      }
    }
    return bitmap;
  }

  static function main() {
    T.start();
    T.guard(function() {
      var output = new BitmapData(200, 120, true, 0);
      var checksum = 0x811c9dc5;
      for (i in 0...60) {
        state = (i + 1) * 0x2545f491;
        var source = filled(1 + random(150), 1 + random(80));
        output.fillRect(output.rect, random(256) << 24 | random(0x1000000));
        var shape = new Shape();
        var x = random(60) - 10, y = random(40) - 10;
        shape.graphics.beginBitmapFill(source, new Matrix(1, 0, 0, 1, x, y), random(2) == 0, false);
        if (random(2) == 0) shape.graphics.drawRect(x, y, source.width, source.height);
        else shape.graphics.drawCircle(random(200), random(120), 10 + random(100));
        output.draw(shape);
        for (value in output.getVector(output.rect))
          checksum = (checksum ^ value) * 0x01000193;
      }
      var got = StringTools.hex(checksum, 8);
      if (got != "908CCB31") T.log("checksum " + got);
      T.check(got == "908CCB31", 1);
      T.pass();
    });
  }
}

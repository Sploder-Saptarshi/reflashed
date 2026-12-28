// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.filters.*;
import flash.geom.*;

// Every pixel of a few hundred shadows, glows, bevels and their gradient forms, of all sizes, strengths and offsets,
// inner and outer, over a filled output and clipped by it. The expected checksums are those of AIR's own loops, which
// native/platform/graphics/shadow_rows.c replaces. The last group is of knockouts only, on outputs with
// opaque and empty areas, which shadow_rows.c steps over. With flashVars count=, more cases, each group's checksum
// logged. A group a frame: all of them in one script would come near its 15 seconds with the interpreter.
class Main {
  static inline var GROUP = 100;
  static var expected:Array<String> = ["9CFAD2BC", "D8D6823F", "1F05DACA", "D49994EC", "D2BCDBEF"];
  static var state = 1;

  static function random(n:Int):Int {
    state = state ^ (state << 13);
    state = state ^ (state >>> 17);
    state = state ^ (state << 5);
    return (state >>> 1) % n;
  }

  static inline function yes():Bool {
    return random(2) == 0;
  }

  static function colour():Int {
    return random(0x1000000);
  }

  static function alpha():Float {
    return random(5) == 0 ? 1. : random(257) / 256;
  }

  static function blur():Float {
    return random(3) == 0 ? random(2) : random(160) / 8;
  }

  static function strength():Float {
    return random(3) == 0 ? 1. : random(2000) / 100;
  }

  static function distance():Float {
    return random(4) == 0 ? 0. : (random(300) - 100) / 10;
  }

  static function angle():Float {
    return random(3) == 0 ? 45. : random(3600) / 10;
  }

  static function quality():Int {
    return 1 + random(3);
  }

  static function type():BitmapFilterType {
    return [BitmapFilterType.INNER, BitmapFilterType.OUTER, BitmapFilterType.FULL][random(3)];
  }

  static function gradient():{colors:Array<UInt>, alphas:Array<Float>, ratios:Array<Int>} {
    var colors:Array<UInt> = [colour(), colour(), colour()];
    return {colors: colors, alphas: [alpha(), alpha(), alpha()], ratios: [0, 64 + random(128), 255]};
  }

  static function filter(kind:Int, isKnockout:Bool):BitmapFilter {
    var knockout = random(5) == 0 || isKnockout;
    switch (kind) {
      case 0:
        return new DropShadowFilter(distance(), angle(), colour(), alpha(), blur(), blur(), strength(), quality(),
          yes(), knockout, random(4) == 0);
      case 1:
        return new GlowFilter(colour(), alpha(), blur(), blur(), strength(), quality(), yes(), knockout);
      case 2:
        return new BevelFilter(distance(), angle(), colour(), alpha(), colour(), alpha(), blur(), blur(), strength(),
          quality(), type(), knockout);
      case 3:
        var g = gradient();
        return new GradientGlowFilter(distance(), angle(), g.colors, g.alphas, g.ratios, blur(), blur(), strength(),
          quality(), type(), knockout);
      default:
        var g = gradient();
        return new GradientBevelFilter(distance(), angle(), g.colors, g.alphas, g.ratios, blur(), blur(), strength(),
          quality(), cast type(), knockout);
    }
  }

  // `scale` 3: big enough for the player with helper threads to share the rows out
  static function source(scale:Int):BitmapData {
    var bitmap = new BitmapData(1 + random(70 * scale), 1 + random(60 * scale), yes(), 0);
    for (i in 0...6) {
      var area = new Rectangle(random(bitmap.width), random(bitmap.height), 1 + random(40 * scale), 1 + random(30 * scale));
      bitmap.fillRect(area, (random(3) == 0 ? 0xff : random(256)) << 24 | colour());
    }
    for (i in 0...20)
      bitmap.setPixel32(random(bitmap.width), random(bitmap.height), random(256) << 24 | colour());
    return bitmap;
  }

  static function main() {
    var vars = flash.Lib.current.loaderInfo.parameters;
    var count:Null<Int> = Std.parseInt(Reflect.field(vars, "count"));
    var cases = count == null ? GROUP * expected.length : count;
    var small = new BitmapData(90, 80, true, 0), large = new BitmapData(270, 240, true, 0);
    var checksum = 0x811c9dc5;
    var next = 0;
    T.start();
    flash.Lib.current.addEventListener(flash.events.Event.ENTER_FRAME, function step(_) T.guard(function() {
      var end = next + GROUP < cases ? next + GROUP : cases;
      for (i in next...end) {
        state = (i + 1) * 0x2545f491;
        var isKnockout = i >= 4 * GROUP;
        var scale = i % 10 == 3 || isKnockout && i % 4 == 0 ? 3 : 1;
        var drawn = source(scale);
        var output = scale == 3 ? large : small;
        output.fillRect(output.rect, random(256) << 24 | colour());
        if (isKnockout) {
          output.fillRect(output.rect, yes() ? 0xff000000 | colour() : 0);
          for (j in 0...4) {
            var area = new Rectangle(random(output.width), random(output.height), 1 + random(80), 1 + random(60));
            output.fillRect(area, [0, 0xff000000 | colour(), random(256) << 24 | colour()][random(3)]);
          }
        }
        // some are filtered onto themselves, a few pixels along
        var is_self = i % 7 == 0;
        if (is_self) output.copyPixels(drawn, drawn.rect, new Point(random(20), random(20)));
        var from = is_self ? output : drawn;
        var area = yes() ? from.rect : new Rectangle(random(from.width), random(from.height), 1 + random(from.width),
          1 + random(from.height));
        var to = is_self && yes() ? new Point(area.x + random(7) - 3, area.y + random(3) - 1) : new Point(random(70)
          - 20, random(60) - 20);
        var applied = filter(i % 5, isKnockout);
        try {
          output.applyFilter(from, area, to, applied);
        } catch (e:Dynamic) {
          checksum = (checksum ^ e.errorID) * 0x01000193;
        }
        for (pixel in output.getVector(output.rect))
          checksum = (checksum ^ pixel) * 0x01000193;
        if (i % GROUP == GROUP - 1) {
          var group = Std.int(i / GROUP);
          var got = StringTools.hex(checksum, 8);
          if (count != null)
            T.log("group " + group + " " + got);
          else {
            if (got != expected[group]) T.log("group " + group + " " + got);
            T.check(got == expected[group], group + 1);
          }
          checksum = 0x811c9dc5;
        }
      }
      next = end;
      if (next < cases) return;
      flash.Lib.current.removeEventListener(flash.events.Event.ENTER_FRAME, step);
      if (count != null) T.log("end");
      T.pass();
    }));
  }
}

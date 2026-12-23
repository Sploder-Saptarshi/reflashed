// movie: swf=11 size=400:400 fps=24 defs=fdb
import flash.filters.*;
import flash.display.*;
import flash.geom.*;

// BitmapData and filters pixel for pixel: one line a picture, with a sum for each of its rows
class Main {
  static var W = 24;
  static var H = 16;

  static function src(t:Bool, kind:Int):BitmapData {
    var b = new BitmapData(W, H, t, 0);
    var r = 12345 + kind;
    for (y in 0...H)
      for (x in 0...W) {
        r = (r * 1103515245 + 12345) & 0x7fffffff;
        var c = (r >> 7) & 0xffffff;
        r = (r * 1103515245 + 12345) & 0x7fffffff;
        var a = (r >> 9) & 255;
        if (kind == 1) {
          c = (x * 11 << 16) | (y * 16 << 8) | (255 - x * 10);
          a = x * y % 256;
        }
        if (kind == 2) {
          var i = x > 6 && x < 18 && y > 4 && y < 12;
          a = i ? 255 : 0;
          c = i ? 0x3366cc : 0;
        }
        b.setPixel32(x, y, (a << 24) | c);
      }
    return b;
  }

  static function out(n:String, b:BitmapData) {
    var s = "";
    for (y in 0...b.height) {
      var h = 0;
      for (x in 0...b.width)
        h = (h << 5) - h + b.getPixel32(x, y);
      s += " " + StringTools.hex(h & 0xffffff, 6);
    }
    trace(n + s);
  }

  static function f(n:String, fl:BitmapFilter) {
    for (k in 0...3) {
      var b = src(true, k);
      var d = new BitmapData(W, H, true, 0);
      d.applyFilter(b, b.rect, new Point(), fl);
      out(n + k, d);
    }
  }

  static function B1() {
    for (t in [true, false])
      for (u in [true, false])
        for (k in 0...2) {
          var m = (t ? " t" : " o") + (u ? "t" : "o") + k;
          var b;
          b = src(u, 1);
          b.colorTransform(b.rect, new ColorTransform(0.5, 1.2, 0.77, 0.9, 10, -20, 30, 5));
          if (t) out("ct" + m, b);
          b = src(u, 1);
          b.copyPixels(src(t, k), b.rect, new Point(1, 1));
          out("copy" + m, b);
          b = src(u, 1);
          b.copyPixels(src(t, k), b.rect, new Point(), null, null, true);
          out("copyA" + m, b);
          b = src(u, 1);
          b.copyPixels(src(t, k), b.rect, new Point(), src(true, 0), new Point(1, 0), true);
          out("copyAA" + m, b);
          b = src(u, 1);
          b.copyPixels(src(t, k), b.rect, new Point(), src(true, 0), new Point(1, 0), false);
          out("copyAN" + m, b);
          b = src(u, 1);
          b.merge(src(t, k), b.rect, new Point(), 0x40, 0x80, 0xc0, 0x33);
          out("merge" + m, b);
          b = src(u, 1);
          b.threshold(src(t, k), b.rect, new Point(), "<", 0x80, 0x44112233, 0xff, true);
          out("thr" + m, b);
          b = src(u, 1);
          b.copyChannel(src(t, k), b.rect, new Point(), 1, 8);
          b.copyChannel(src(t, k), b.rect, new Point(), 8, 2);
          out("chan" + m, b);
          var p = [for (i in 0...256) i * 0x10203];
          b = src(u, 1);
          b.paletteMap(src(t, k), b.rect, new Point(), p, null, p, null);
          out("pal" + m, b);
        }
  }

  static function B2() {
    var modes:Array<Dynamic> = [
      "normal",
      "layer",
      "multiply",
      "screen",
      "lighten",
      "darken",
      "add",
      "subtract",
      "difference",
      "invert",
      "overlay",
      "hardlight",
      "alpha",
      "erase"
    ];
    for (t in [true, false])
      for (u in [true, false])
        for (md in modes) {
          var b = src(u, 1);
          b.draw(src(t, 0), null, null, md);
          out("draw " + md + (t ? " t" : " o") + (u ? "t" : "o"), b);
        }
    for (t in [true, false])
      for (u in [true, false])
        for (md in ["normal", "multiply", "overlay"]) {
          var b = src(u, 1);
          b.draw(src(t, 0), null, new ColorTransform(0.6, 1.1, 1, 0.7, 20, -9, 0, 3), cast md);
          out("drawct " + md + (t ? " t" : " o") + (u ? "t" : "o"), b);
        }
  }

  static function B3() {
    for (t in [true, false])
      for (u in [true, false])
        for (sm in [false, true])
          for (i in 0...5) {
            var b = src(u, 1);
            var m = [
              new Matrix(1, 0, 0, 1, 0.5, 0.25),
              new Matrix(1.7, 0, 0, 1.3, -3, -2),
              new Matrix(0.45, 0, 0, 0.6, 2, 1),
              new Matrix(0.8, 0.5, -0.4, 0.9, 3, -1),
              new Matrix(-1, 0, 0, 1, 24, 0)
            ][i];
            b.draw(src(t, 0), m, null, null, null, sm);
            out("mat" + i + (sm ? "s" : "n") + (t ? " t" : " o") + (u ? "t" : "o"), b);
          }
    var b = src(true, 1);
    b.scroll(3, -2);
    out("scroll", b);
    b = new BitmapData(W, H, true, 0);
    b.noise(5, 0, 255, 7, false);
    out("noise", b);
    b.noise(9, 10, 99, 15, true);
    out("noiseg", b);
    b.perlinNoise(8, 6, 3, 4, true, true, 7, false, null);
    out("perlin", b);
    b.perlinNoise(13, 9, 2, 44, false, false, 15, false, [new Point(3, 2)]);
    out("perlin2", b);
    b.perlinNoise(8, 6, 1, 4, false, true, 7, true, null);
    out("perling", b);
    b = src(true, 0);
    b.pixelDissolve(src(false, 1), b.rect, new Point(), 33, 100, 0xff00ff00);
    out("dissolve", b);
    b.fillRect(new Rectangle(1.5, 1.5, 3.2, 3.7), 0x80402010);
    b.floodFill(10, 10, 0x40ffffff);
    out("fill", b);
    var h = src(true, 0).histogram();
    trace("== hist");
    for (c in h)
      trace(c.join(" "));
  }

  static function F1() {
    f("blur4", new BlurFilter(4, 4, 1));
    f("blur5.5q3", new BlurFilter(5.5, 3, 3));
    f("blur8q2", new BlurFilter(8, 8, 2));
    f("glow", new GlowFilter(0xff8000, 0.7, 6, 6, 2, 1));
    f("glowin", new GlowFilter(0x00ff00, 1, 4, 4, 1.5, 2, true));
    f("glowko", new GlowFilter(0xff, 1, 5, 5, 3, 1, false, true));
  }

  static function F2() {
    f("ds", new DropShadowFilter(4, 45, 0, 1, 4, 4, 1, 1));
    f("ds2", new DropShadowFilter(3, 120, 0x334455, 0.6, 7, 3, 2, 3));
    f("dsin", new DropShadowFilter(4, 45, 0, 1, 4, 4, 1, 1, true));
    f("dsho", new DropShadowFilter(4, 45, 0x808080, 1, 4, 4, 1, 1, false, false, true));
    f("bevel", new BevelFilter(4, 45, 0xffffff, 1, 0, 1, 4, 4, 1, 1));
    f("bevelfull", new BevelFilter(2, 200, 0xffff00, 0.5, 0xff, 0.8, 6, 6, 2, 2, cast "full"));
  }

  static function F3() {
    f("gglow",
      new GradientGlowFilter(4, 45, [0xffffff, 0xff0000, 0xffff00], [0, 1, 1], [0, 63, 255], 6, 6, 2.5, 3,
        cast "outer"));
    f("gbevel",
      new GradientBevelFilter(4, 225, [0xffffff, 0xcccccc, 0], [1, 0, 1], [0, 128, 255], 8, 8, 2, 1,
        cast "inner"));
    f("conv", new ConvolutionFilter(3, 3, [0, -1, 0, -1, 5, -1, 0, -1, 0], 1));
    f("conv2", new ConvolutionFilter(3, 3, [1, 2, 1, 2, 4, 2, 1, 2, 1], 16, 3.5, false, true));
    f("conv3", new ConvolutionFilter(5, 2, [1, 1, 1, 1, 1, 2, 2, 2, 2, 2], 0, 0, true, false, 0x336699, 0.4));
    for (m in ["wrap", "clamp", "ignore", "color"])
      f("disp" + m,
        new DisplacementMapFilter(src(false, 1), new Point(2, 1), 1, 4, 20.5, -13, cast m, 0x884422, 0.5));
  }

  static function main() {
    B1();
    B2();
    B3();
    F1();
    F2();
    F3();
  }
}

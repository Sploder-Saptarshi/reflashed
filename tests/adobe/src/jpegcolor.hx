// movie: swf=11 size=400:400 fps=24 defs=fdb
// JPEG decoding: every pixel of synthetic pictures (progressive 4:2:0 37x33, 4:2:2 35x32, 4:2:0 33x35, 4:2:0
// 48x48), native/platform/graphics/jpeg_colors.c
import flash.display.*;

@:bitmap("assets/jpeg_g.jpg") class G extends BitmapData {}
@:bitmap("assets/jpeg_a.jpg") class A extends BitmapData {}
@:bitmap("assets/jpeg_b.jpg") class B extends BitmapData {}
@:bitmap("assets/jpeg_c.jpg") class C extends BitmapData {}

class Main {
  static function main() {
    for (p in ([["g", new G(0,
      0)], ["a", new A(0, 0)], ["b", new B(0, 0)], ["c", new C(0, 0)]] : Array<Dynamic>)) {
      var b:BitmapData = p[1];
      for (y in 0...32) {
        var s = p[0] + StringTools.hex(y, 2) + " ";
        for (x in b.width - 32...b.width)
          s += StringTools.hex(b.getPixel(x, y), 6);
        untyped __global__["trace"](s);
      }
    }
  }
}

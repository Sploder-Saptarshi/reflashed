// movie: swf=11 size=640:480 fps=30
// Still frame for pixel checks (native pphost vs WASM, hand-written raster routines): render.hx's
// scene with fixed positions and angles, no text, no animation.
import flash.display.*;
import flash.geom.Matrix;
import flash.filters.BlurFilter;

class Main extends Sprite {
  var seed = 12345;

  function rnd():Float {
    seed = (seed * 1103515245 + 12345) & 0x7fffffff;
    return seed / 2147483648.0;
  }

  public function new() {
    super();
    graphics.beginFill(0x203040);
    graphics.drawRect(0, 0, 640, 480);
    graphics.endFill();
    for (i in 0...200) {
      var s = new Shape();
      var m = new Matrix();
      m.createGradientBox(60, 60, 0, -30, -30);
      s.graphics.beginGradientFill(GradientType.RADIAL, [0xff0000 + i * 1000, 0x0000ff, 0x00ff00],
        [1, 0.6, 0.2], [0, 128, 255], m);
      if (i % 3 == 0) s.graphics.drawRoundRect(-30, -20, 60, 40, 12);
      else if (i % 3 == 1) s.graphics.drawCircle(0, 0, 25);
      else {
        s.graphics.moveTo(-30, 20);
        s.graphics.curveTo(0, -60, 30, 20);
        s.graphics.lineTo(-30, 20);
      }
      s.graphics.endFill();
      s.graphics.lineStyle(2, 0xffffff, 0.5);
      s.graphics.drawCircle(0, 0, 10);
      s.x = rnd() * 640;
      s.y = rnd() * 480;
      s.rotation = rnd() * 360;
      s.alpha = 0.5 + (i % 5) * 0.1;
      addChild(s);
    }
    var bd = new BitmapData(64, 64, true, 0);
    for (y in 0...64)
      for (x in 0...64)
        bd.setPixel32(x, y, 0xff000000 | ((x * 4) << 16) | ((y * 4) << 8) | ((x ^ y) * 4));
    for (i in 0...40) {
      var b = new Bitmap(bd);
      b.smoothing = (i % 2 == 0);
      b.x = rnd() * 640;
      b.y = rnd() * 480;
      b.rotation = rnd() * 360;
      b.scaleX = b.scaleY = 0.8 + (i % 4) * 0.4;
      b.alpha = (i % 3 == 0) ? 0.6 : 1.0;
      addChild(b);
    }
    for (i in 0...30) {
      var l = new Shape();
      l.graphics.lineStyle(1 + (i % 4), 0xffffff - i * 0x070503, 0.3 + (i % 7) * 0.1);
      l.graphics.moveTo(rnd() * 640, rnd() * 480);
      l.graphics.curveTo(rnd() * 640, rnd() * 480, rnd() * 640, rnd() * 480);
      addChild(l);
    }
    var lg = new Shape();
    var m2 = new Matrix();
    m2.createGradientBox(640, 80, 0.3, 0, 400);
    lg.graphics.beginGradientFill(GradientType.LINEAR, [0x000000, 0xffffff], [0.0, 0.8], [0, 255], m2);
    lg.graphics.drawRect(0, 400, 640, 80);
    lg.graphics.endFill();
    addChild(lg);
    var blur = new Sprite();
    blur.graphics.beginFill(0xffcc00, 0.7);
    blur.graphics.drawCircle(0, 0, 60);
    blur.graphics.endFill();
    blur.filters = [new BlurFilter(8, 8, 2)];
    blur.x = 320;
    blur.y = 240;
    addChild(blur);
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

// movie: swf=11 size=640:480 fps=60 colour=000000
// Software-renderer benchmark: 200 rotating gradient/alpha vector sprites, 40 smoothed rotated
// bitmaps, a blurred layer and text.
import flash.display.*;
import flash.geom.Matrix;
import flash.filters.BlurFilter;
import flash.text.TextField;

class Main extends Sprite {
  var n = 0;
  var items:Array<DisplayObject> = [];

  public function new() {
    super();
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
      s.x = Math.random() * 640;
      s.y = Math.random() * 480;
      s.alpha = 0.5 + (i % 5) * 0.1;
      addChild(s);
      items.push(s);
    }
    var bd = new BitmapData(64, 64, true, 0);
    for (y in 0...64)
      for (x in 0...64)
        bd.setPixel32(x, y, 0xff000000 | ((x * 4) << 16) | ((y * 4) << 8) | ((x ^ y) * 4));
    for (i in 0...40) {
      var b = new Bitmap(bd);
      b.smoothing = true;
      b.x = Math.random() * 640;
      b.y = Math.random() * 480;
      b.scaleX = b.scaleY = 0.8 + (i % 4) * 0.4;
      addChild(b);
      items.push(b);
    }
    var blur = new Sprite();
    blur.graphics.beginFill(0xffcc00, 0.7);
    blur.graphics.drawCircle(0, 0, 60);
    blur.graphics.endFill();
    blur.filters = [new BlurFilter(8, 8, 2)];
    blur.x = 320;
    blur.y = 240;
    addChild(blur);
    items.push(blur);
    var t = new TextField();
    t.width = 600;
    t.text = "Reflashed software renderer benchmark 0123456789";
    t.textColor = 0xffffff;
    addChild(t);
    addEventListener(flash.events.Event.ENTER_FRAME, function(e) {
      n++;
      for (i in 0...items.length) {
        var s = items[i];
        s.rotation += 1 + (i % 7);
        s.x += Math.cos(n * 0.02 + i) * 2;
        s.y += Math.sin(n * 0.03 + i) * 2;
      }
      t.text = "frame " + n;
    });
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

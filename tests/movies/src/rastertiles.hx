// movie: swf=11.4 size=320:240 fps=12 defs=swf-use-doabc,native-trace
import flash.display.*;
import flash.geom.*;

// how long ordinary art takes to draw: small shapes, few of them over each other (Main.hx compares the
// pixels)
class Tiles {
  static function tile(kind:Int):Sprite {
    var s = new Sprite(), g = s.graphics, m = new Matrix();
    m.createGradientBox(44, 52, 1, 0, 0);
    g.beginGradientFill(kind == 1 ? GradientType.RADIAL : GradientType.LINEAR,
      [0x336699, 0xffcc00, 0x112233], [1, 1, 1], [0, 128, 255], m);
    g.drawRoundRect(1, 1, 44, 52, 16, 16);
    g.endFill();
    g.lineStyle(1.5, 0x101010, 1);
    g.beginFill(0x88aa44, kind == 2 ? 0.6 : 1);
    g.moveTo(5, 8);
    g.curveTo(22, 1, 38, 9);
    g.curveTo(44, 30, 30, 45);
    g.curveTo(14, 50, 7, 33);
    g.curveTo(2, 20, 5, 8);
    g.endFill();
    g.lineStyle();
    g.beginFill(0xffffff, 0.35);
    g.drawEllipse(9, 9, 20, 12);
    g.endFill();
    g.beginFill(0x202020);
    g.drawCircle(18, 25, 4);
    g.drawCircle(30, 25, 4);
    g.endFill();
    return s;
  }

  static function main() {
    var root = new Sprite(), g = root.graphics, m = new Matrix();
    m.createGradientBox(640, 480, 1.57, 0, 0);
    g.beginGradientFill(GradientType.LINEAR, [0x99ccff, 0xffffff], [1, 1], [0, 255], m);
    g.drawRect(0, 0, 640, 480);
    g.endFill();
    for (i in 0...96) {
      var t = tile(i % 3);
      t.x = (i % 12) * 53 + 1.3 * (i % 7);
      t.y = Std.int(i / 12) * 59 + 0.7 * (i % 5);
      t.rotation = (i * 7) % 11 - 5;
      root.addChild(t);
    }
    var b = new BitmapData(640, 480, true, 0), st = flash.Lib.current.stage, best = 1e9, n = 0, sum = 0;
    st.quality = StageQuality.HIGH;
    flash.Lib.current.addEventListener("enterFrame", function(_) {
      if (n++ > 60) {
        if (n == 62) {
          var v = b.getVector(b.rect), h = 0;
          for (x in v)
            h = h * 31 + (x : Int);
          flash.Lib.trace("tiles\t" + best + "\tsum " + StringTools.hex(h, 8));
          flash.Lib.trace("done");
        }
        return;
      }
      var t = flash.Lib.getTimer();
      for (k in 0...6) {
        b.fillRect(b.rect, 0);
        b.draw(root);
      }
      var d = (flash.Lib.getTimer() - t) / 6;
      if (d < best) best = d;
    });
  }
}

// movie: swf=11 size=640:480 fps=30
// movie: name=rasterpaths_low swf=11 size=640:480 fps=30 defs=qlow
// movie: name=rasterpaths_med swf=11 size=640:480 fps=30 defs=qmed
// movie: name=rasterpaths_best swf=11 size=640:480 fps=30 defs=qbest
// Still frame that reaches the less common per-pixel compositing paths (masks, blend modes,
// layers, inverted/erase, wide strokes), for pixel checks of the renderer (native/platform/graphics/).
import flash.display.*;
import flash.geom.Matrix;

class Main extends Sprite {
  var seed = 777;

  function rnd():Float {
    seed = (seed * 1103515245 + 12345) & 0x7fffffff;
    return seed / 2147483648.0;
  }

  function blob(c:Int, a:Float, r:Float):Shape {
    var s = new Shape();
    var m = new Matrix();
    m.createGradientBox(r * 2, r * 2, 0.5, -r, -r);
    s.graphics.beginGradientFill(GradientType.LINEAR, [c, 0xffffff - c], [a, a * 0.5], [0, 255], m);
    s.graphics.drawCircle(0, 0, r);
    s.graphics.endFill();
    return s;
  }

  public function new() {
    super();
    #if qlow flash.Lib.current.stage.quality = StageQuality.LOW; #end
    #if qmed flash.Lib.current.stage.quality = StageQuality.MEDIUM; #end
    #if qbest flash.Lib.current.stage.quality = StageQuality.BEST; #end
    graphics.beginFill(0x405060);
    graphics.drawRect(0, 0, 640, 480);
    graphics.endFill();
    var modes = [
      BlendMode.MULTIPLY,
      BlendMode.SCREEN,
      BlendMode.ADD,
      BlendMode.SUBTRACT,
      BlendMode.DIFFERENCE,
      BlendMode.LIGHTEN,
      BlendMode.DARKEN,
      BlendMode.OVERLAY,
      BlendMode.HARDLIGHT,
      BlendMode.INVERT,
      BlendMode.LAYER,
      BlendMode.NORMAL
    ];
    for (i in 0...60) {
      var s = blob(Std.int(rnd() * 0xffffff), 0.4 + rnd() * 0.6, 15 + rnd() * 40);
      s.x = rnd() * 640;
      s.y = rnd() * 240;
      s.blendMode = modes[i % modes.length];
      addChild(s);
    }
    for (i in 0...8) { // vector masks over overlapping shapes
      var holder = new Sprite();
      holder.x = 40 + i * 75;
      holder.y = 300;
      for (k in 0...5) {
        var s = blob(0x3355ff + k * 0x202000 + i * 0x10, 0.7, 25);
        s.x = rnd() * 40;
        s.y = rnd() * 60;
        holder.addChild(s);
      }
      var mk = new Shape();
      mk.graphics.beginFill(0);
      if (i % 2 == 0) mk.graphics.drawCircle(25, 40, 30);
      else {
        mk.graphics.moveTo(0, 0);
        mk.graphics.curveTo(60, 10, 50, 80);
        mk.graphics.lineTo(0, 70);
      }
      mk.graphics.endFill();
      holder.addChild(mk);
      holder.mask = mk;
      if (i % 3 == 0) holder.blendMode = BlendMode.LAYER;
      if (i % 4 == 1) holder.alpha = 0.6;
      addChild(holder);
    }
    for (i in 0...6) {
      var c = new Sprite();
      c.x = 20 + i * 100;
      c.y = 400;
      c.scrollRect = new flash.geom.Rectangle(5, 5, 70, 60);
      for (k in 0...4) {
        var s = blob(0xff8800 - k * 0x3300, 0.8, 30);
        s.x = 20 + k * 15;
        s.y = 30 + rnd() * 20;
        s.rotation = rnd() * 90;
        c.addChild(s);
      }
      addChild(c);
    }
    var er = new Sprite();
    er.blendMode = BlendMode.LAYER;
    er.x = 500;
    er.y = 40;
    er.addChild(blob(0x00ff00, 1, 50));
    var e = blob(0, 1, 25);
    e.blendMode = BlendMode.ERASE;
    er.addChild(e);
    var al = blob(0xff00ff, 1, 20);
    al.x = 30;
    al.blendMode = BlendMode.ALPHA;
    er.addChild(al);
    addChild(er);
    var st = new Shape();
    st.graphics.lineStyle(14, 0xffee00, 0.5, false, LineScaleMode.NORMAL, CapsStyle.ROUND, JointStyle.MITER);
    for (k in 0...6)
      st.graphics.lineTo(rnd() * 640, rnd() * 480);
    addChild(st);
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

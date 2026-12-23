// movie: swf=11.4 size=320:240 fps=12 defs=swf-use-doabc,native-trace
// Random vector scenes through BitmapData.draw: traces a checksum of every scene's pixels, so that two builds
// of the player (or the player and Adobe's) can be compared. flashVars: from, count.
import flash.display.*;
import flash.geom.*;
import flash.filters.*;

class Main {
  static var r = 1;

  static function rnd():Float {
    r = (r * 1103515245 + 12345) & 0x7fffffff;
    return (r >> 8) / 8388608;
  }

  static function ri(n:Int):Int
    return Std.int(rnd() * n);

  static function pick<T>(a:Array<T>):T
    return a[ri(a.length)];

  static var tile:BitmapData;
  static var tileA:BitmapData;
  static var W = 150;
  static var H = 110;

  static function co(m:Int):Float {
    var v = rnd() * (m + 60) - 30;
    return switch (ri(4)) {
      case 0: Math.round(v);
      case 1: Math.round(v * 4) / 4;
      default: v;
    }
  }

  static function alpha():Float
    return pick([1., 1., 1., 0.5, 0.25, 0.8, 0., 0.996, rnd()]);

  static function mat():Matrix {
    var m = new Matrix();
    m.createGradientBox(20 + rnd() * 120, 20 + rnd() * 120, rnd() * 6, co(W) / 2, co(H) / 2);
    return m;
  }

  static function fill(g:Graphics) {
    switch (ri(10)) {
      case 0: g.beginGradientFill(GradientType.LINEAR, [ri(0xffffff), ri(0xffffff), ri(0xffffff)],
          [alpha(), alpha(), alpha()], [0, 90 + ri(80), 255], mat(),
          pick([SpreadMethod.PAD, SpreadMethod.REFLECT, SpreadMethod.REPEAT]));
      case 1: g.beginGradientFill(GradientType.RADIAL, [ri(0xffffff), ri(0xffffff)], [alpha(), 1], [0, 255],
          mat(), pick([SpreadMethod.PAD, SpreadMethod.REPEAT]), InterpolationMethod.RGB, pick([0., 0., 0.6]));
      case 2:
        var m = new Matrix();
        if (ri(2) == 0) {
          m.rotate(rnd() * 6);
          m.scale(0.3 + rnd() * 2, 0.3 + rnd() * 2);
        }
        m.translate(ri(40), ri(40));
        g.beginBitmapFill(ri(2) == 0 ? tile : tileA, m, ri(3) > 0, ri(2) == 0);
      default: g.beginFill(ri(0xffffff), alpha());
    }
  }

  static function path(g:Graphics) {
    switch (ri(6)) {
      case 0: g.drawRect(co(W), co(H), rnd() * 90, rnd() * 70);
      case 1: g.drawRect(ri(W), ri(H), ri(80), ri(60));
      case 2: g.drawEllipse(co(W), co(H), rnd() * 90, rnd() * 70);
      case 3: g.drawRoundRect(co(W), co(H), 10 + rnd() * 80, 10 + rnd() * 60, 12, 12);
      default:
        g.moveTo(co(W), co(H));
        for (i in 0...3 + ri(7))
          if (ri(2) == 0) g.lineTo(co(W), co(H));
          else
            g.curveTo(co(W), co(H), co(W), co(H));
    }
  }

  static function shape():Shape {
    var s = new Shape(), g = s.graphics;
    for (k in 0...1 + ri(3)) {
      if (ri(3) == 0) g.lineStyle(pick([0., 0.5, 1., 2.5, 9., 20.]), ri(0xffffff), alpha(), ri(3) == 0,
        pick([LineScaleMode.NORMAL, LineScaleMode.NONE]),
        pick([CapsStyle.ROUND, CapsStyle.SQUARE, CapsStyle.NONE]),
        pick([JointStyle.ROUND, JointStyle.MITER, JointStyle.BEVEL]));
      else
        g.lineStyle();
      if (ri(6) == 0 && ri(2) == 0) {
        path(g);
        continue;
      }
      fill(g);
      path(g);
      if (ri(3) == 0) path(g);
      g.endFill();
    }
    if (ri(4) == 0) {
      s.rotation = ri(360);
      s.scaleX = 0.4 + rnd();
    }
    if (ri(4) == 0) {
      s.x = rnd() * 20;
      s.y = rnd() * 20;
    }
    if (ri(6) == 0) s.transform.colorTransform = new ColorTransform(rnd(), rnd(), rnd(), pick([1., rnd()]),
      ri(100) - 50, ri(100) - 50, 0, 0);
    if (ri(6) == 0) s.alpha = rnd();
    return s;
  }

  static function scene():Sprite {
    var s = new Sprite(), n = pick([1, 2, 5, 12, 40]), plain = ri(2) == 0;
    for (i in 0...n) {
      var c = shape();
      s.addChild(c);
      if (plain) continue;
      if (ri(5) == 0) c.blendMode = cast pick([
        "layer",
        "multiply",
        "screen",
        "lighten",
        "darken",
        "difference",
        "add",
        "subtract",
        "invert",
        "alpha",
        "erase",
        "overlay",
        "hardlight"
      ]);
      if (ri(10) == 0) {
        var m = shape();
        s.addChild(m);
        c.mask = m;
        if (ri(3) == 0) {
          c.cacheAsBitmap = true;
          m.cacheAsBitmap = true;
        }
      }
      if (ri(16) == 0) c.filters = [
        pick([
          cast(new GlowFilter(ri(0xffffff), 1, 5, 5), BitmapFilter),
          new BlurFilter(3, 4),
          new DropShadowFilter(3)
        ])
      ];
      if (ri(10) == 0) c.cacheAsBitmap = true;
    }
    if (ri(8) == 0) s.scrollRect = new Rectangle(ri(20), ri(20), 60 + ri(60), 50 + ri(50));
    return s;
  }

  static function info(o:DisplayObject, t:String):String {
    var l = [t
      + Type.getClassName(Type.getClass(o))
      + " "
      + o.getBounds(o.parent == null ? o : o.parent)
      + " blend "
      + o.blendMode
      + " alpha "
      + o.alpha
      + " mask "
      + (o.mask != null)
      + " cache "
      + o.cacheAsBitmap
      + " filters "
      + o.filters
      + " scroll "
      + o.scrollRect
      + " ct "
      + o.transform.colorTransform];
    if (Std.isOfType(o, DisplayObjectContainer)) {
      var c:DisplayObjectContainer = cast o;
      for (i in 0...c.numChildren)
        l.push(info(c.getChildAt(i), t + "  "));
    }
    return l.join("\n");
  }

  static function sum(b:BitmapData):Int {
    var v = b.getVector(b.rect), h = 0;
    for (i in 0...v.length)
      h = h * 31 + (v[i] : Int);
    return h;
  }

  static function main() {
    var root = flash.Lib.current, p = root.loaderInfo.parameters,
      from = p.from == null ? 1 : Std.parseInt(p.from),
      count = p.count == null ? 200 : Std.parseInt(p.count), i = from;
    tile = new BitmapData(17, 13, false, 0);
    tile.noise(5);
    tileA = new BitmapData(19, 11, true, 0);
    tileA.noise(9, 0, 255, 15);
    var q = [
      StageQuality.LOW,
      StageQuality.MEDIUM,
      StageQuality.HIGH,
      StageQuality.HIGH,
      StageQuality.HIGH,
      StageQuality.BEST
    ];
    root.addEventListener("enterFrame", function(_) {
      var out = [];
      for (k in 0...20) {
        if (i >= from + count) break;
        r = i * 7919;
        for (j in 0...5)
          rnd();
        root.stage.quality = pick(q);
        var clear = ri(2) == 0,
          b = new BitmapData(W, H, clear, clear ? pick([0, 0, 0x80204060]) : 0x7799bb), s = scene(),
          m = null;
        if (ri(3) == 0) {
          m = new Matrix();
          m.scale(0.5 + rnd(), 0.5 + rnd());
          m.translate(rnd() * 9, rnd() * 9);
        }
        b.draw(s, m, null, null, ri(8) == 0 ? new Rectangle(ri(50), ri(50), ri(90), ri(60)) : null,
          ri(2) == 0);
        if (ri(3) == 0) b.draw(scene());
        if (p.dump != null) {
          var v = b.getVector(b.rect), l = [];
          for (y in 0...H)
            l.push([for (x in 0...W) StringTools.hex(v[y * W + x], 8)].join(","));
          flash.Lib.trace("row " + l.join("\nrow "));
          flash.Lib.trace(info(s, ""));
        }
        out.push(i + ":" + StringTools.hex(sum(b), 8));
        b.dispose();
        i++;
      }
      if (out.length > 0) flash.Lib.trace(out.join(" "));
      if (out.length > 0 && i >= from + count) flash.Lib.trace("done");
    });
  }
}

// movie: swf=32 size=800:600 fps=30 defs=native-trace,network-sandbox
import flash.display.*;
import flash.filters.*;
import flash.geom.*;
import flash.events.Event;

// Times (ms per draw, least of the rounds) what Flash Player's renderer does for MovieClip effects, with
// BitmapData.draw (which is the renderer the stage uses), so that Adobe's player and this one can be
// compared: the same movie prints a line per case.
class Main {
  static var dst = new BitmapData(800, 600, true, 0xff336699);
  static var cases:Array<{n:String, f:Void->Void}> = [];

  static function shape(vec:Bool) {
    var s = new Sprite(), r = 7;
    function rnd() {
      r = (r * 1103515245 + 12345) & 0x7fffffff;
      return (r >> 8) / 8388608;
    }
    for (i in 0...60) {
      var c = new Shape(), g = c.graphics;
      g.beginFill(Std.int(rnd() * 0xffffff), 0.7);
      if (vec) {
        g.moveTo(0, 0);
        for (k in 0...12)
          g.curveTo(rnd() * 160 - 80, rnd() * 160 - 80, rnd() * 160 - 80, rnd() * 160 - 80);
      } else
        g.drawRect(-60, -60, 120, 120);
      g.endFill();
      c.x = rnd() * 800;
      c.y = rnd() * 600;
      s.addChild(c);
    }
    return s;
  }

  static function pic(w:Int, h:Int, tr:Bool) {
    var b = new BitmapData(w, h, tr, 0);
    b.perlinNoise(60, 60, 3, 5, false, true, tr ? 15 : 7);
    return b;
  }

  static function all(o:DisplayObject) {
    var s = new Sprite();
    s.addChild(o);
    return s;
  }

  static function main() {
    var modes = [
      "normal",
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
    ];
    var src = pic(800, 600, true), opaque = pic(800, 600, false);
    for (m in modes) {
      var b = new Bitmap(src);
      var h = all(b);
      b.blendMode = cast m;
      cases.push({n: "bitmap " + m, f: function() dst.draw(h)});
    }
    for (m in ["layer", "multiply", "add", "overlay"]) {
      var v = shape(true);
      var h = all(v);
      for (i in 0...v.numChildren)
        v.getChildAt(i).blendMode = cast m;
      cases.push({n: "60 shapes " + m, f: function() dst.draw(h)});
    }
    var v = shape(true);
    cases.push({n: "60 shapes", f: function() dst.draw(v)});
    var va = shape(true);
    var ha = all(va);
    va.alpha = 0.5;
    cases.push({n: "60 shapes alpha 0.5", f: function() dst.draw(ha)});
    var hc = all(new Bitmap(src));
    hc.getChildAt(0).transform.colorTransform = new ColorTransform(0.8, 1.2, 0.5, 0.9, 20, -10, 5, 0);
    cases.push({n: "bitmap colortransform", f: function() dst.draw(hc)});
    function fil(n:String, f:Array<BitmapFilter>) {
      var b = new Bitmap(src), h = all(b), k = 0;
      b.width = 400;
      b.height = 300;
      cases.push({n: "filter " + n, f: function() {
        b.filters = f;
        dst.draw(h);
      }});
    }
    fil("blur 8", [new BlurFilter(8, 8, 1)]);
    fil("blur 8 q3", [new BlurFilter(8, 8, 3)]);
    fil("blur 5.5 q2", [new BlurFilter(5.5, 5.5, 2)]);
    fil("glow", [new GlowFilter(0xff0000, 1, 10, 10, 2, 2)]);
    fil("shadow", [new DropShadowFilter()]);
    fil("bevel", [new BevelFilter()]);
    fil("gradientglow", [new GradientGlowFilter(4, 45, [0xff0000, 0xffff], [0, 1], [0, 255], 8, 8)]);
    fil("colormatrix", [
      new ColorMatrixFilter([.3, .6, .1, 0, 0, .3, .6, .1, 0, 0, .3, .6, .1, 0, 0, 0, 0, 0, 1, 0])
    ]);
    fil("convolution", [new ConvolutionFilter(3, 3, [0, 1, 0, 1, 4, 1, 0, 1, 0], 8)]);
    fil("displacement", [
      new DisplacementMapFilter(opaque, new Point(), 1, 2, 20, 20, DisplacementMapFilterMode.WRAP)
    ]);
    for (sm in [false, true]) {
      var b = new Bitmap(src, PixelSnapping.NEVER, sm), h = all(b);
      b.rotation = 20;
      b.x = 150;
      b.scaleX = b.scaleY = 0.9;
      cases.push({n: "bitmap rotated" + (sm ? " smooth" : ""), f: function() dst.draw(h)});
    }
    var mk = all(new Bitmap(src)), mm = new Shape();
    mm.graphics.beginFill(0);
    mm.graphics.drawCircle(400, 300, 280);
    mk.addChild(mm);
    mk.getChildAt(0).mask = mm;
    cases.push({n: "masked bitmap", f: function() dst.draw(mk)});
    var am = all(new Bitmap(src)), ag = new Bitmap(pic(800, 600, true));
    am.addChild(ag);
    am.getChildAt(0).cacheAsBitmap = ag.cacheAsBitmap = true;
    am.getChildAt(0).mask = ag;
    cases.push({n: "alpha mask", f: function() dst.draw(am)});
    var gr = new Shape(), mt = new Matrix();
    mt.createGradientBox(800, 600, 0.5);
    gr.graphics.beginGradientFill(GradientType.RADIAL, [0xff0000, 0xff00, 0xff], [1, .5, 1], [0, 128, 255],
      mt);
    gr.graphics.drawRect(0, 0, 800, 600);
    cases.push({n: "gradient", f: function() dst.draw(gr)});
    var tf = new flash.text.TextField();
    tf.width = 800;
    tf.height = 600;
    tf.multiline = tf.wordWrap = true;
    var t = "";
    for (i in 0...400)
      t += "Flash Player ";
    tf.text = t;
    cases.push({n: "text", f: function() dst.draw(tf)});
    var only = flash.Lib.current.loaderInfo.parameters.only,
      rounds = 6; // FlashVar only=<regex>: those cases, for longer
    if (only != null) {
      cases = cases.filter(function(c) return new EReg(only, "").match(c.n));
      rounds = 40;
    }
    var i = 0;
    flash.Lib.current.addEventListener(Event.ENTER_FRAME, function(_) {
      if (i >= cases.length) {
        if (i++ == cases.length) haxe.Log.trace("ready", null);
        return;
      }
      var c = cases[i++], best = 1e9;
      c.f();
      for (r in 0...rounds) {
        var t0 = haxe.Timer.stamp(), n = 0, t = t0;
        do {
          c.f();
          n++;
          t = haxe.Timer.stamp();
        } while (t - t0 < 0.04);
        best = Math.min(best, (t - t0) / n * 1000);
      }
      haxe.Log.trace(c.n + "\t" + Std.int(best * 100) / 100, null);
    });
  }
}

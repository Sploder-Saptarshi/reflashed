// movie: swf=32 size=400:400 fps=30
import flash.display.*;
import flash.media.*;
import flash.net.*;
import flash.geom.*;
import flash.filters.*;

class VideoTransforms extends Sprite {
  static var n = 0;

  function cell(f:Video->Void) {
    var c = new Sprite();
    c.x = 10 + (n % 5) * 200;
    c.y = 10 + Std.int(n / 5) * 160;
    n++;
    addChild(c);
    c.graphics.beginFill(0x305080);
    c.graphics.drawRect(0, 0, 190, 150);
    c.graphics.endFill();
    var nc = new NetConnection();
    nc.connect(null);
    var ns = new NetStream(nc);
    ns.client = {};
    var v = new Video(128, 96);
    v.attachNetStream(ns);
    v.x = 20;
    v.y = 20;
    c.addChild(v);
    f(v);
    ns.play("p.flv");
    keep.push(ns);
  }

  static var keep:Array<Dynamic> = [];

  function m(v:Video, a:Float, b:Float, c:Float, d:Float, x:Float, y:Float)
    v.transform.matrix = new Matrix(a, b, c, d, x, y);

  function rot(v:Video, deg:Float, s:Float) {
    var q = new Matrix();
    q.translate(-64, -48);
    q.scale(s, s);
    q.rotate(deg * Math.PI / 180);
    q.translate(95, 75);
    v.transform.matrix = q;
  }

  public function new() {
    super();
    var stage = flash.Lib.current.stage;
    stage.scaleMode = StageScaleMode.NO_SCALE;
    stage.align = StageAlign.TOP_LEFT;
    graphics.beginFill(0x808080);
    graphics.drawRect(0, 0, 1010, 810);
    graphics.endFill();
    cell(function(v) {});
    cell(function(v) {
      v.smoothing = true;
    });
    cell(function(v) {
      v.width = 160;
      v.height = 120;
    });
    cell(function(v) {
      v.width = 160;
      v.height = 120;
      v.smoothing = true;
    });
    cell(function(v) {
      v.x = 20.5;
      v.y = 20.5;
    });
    cell(function(v) {
      v.x = 20.5;
      v.y = 20.35;
      v.smoothing = true;
    });
    cell(function(v) {
      v.width = 70;
      v.height = 50;
    });
    cell(function(v) {
      v.width = 70;
      v.height = 50;
      v.smoothing = true;
    });
    cell(function(v) {
      rot(v, 30, 1);
    });
    cell(function(v) {
      rot(v, 30, 1);
      v.smoothing = true;
    });
    cell(function(v) {
      rot(v, 90, 1);
    });
    cell(function(v) {
      rot(v, 180, 1.2);
      v.smoothing = true;
    });
    cell(function(v) {
      m(v, -1, 0, 0, 1, 150, 20);
    });
    cell(function(v) {
      m(v, 1, 0, 0, -1, 20, 120);
      v.smoothing = true;
    });
    cell(function(v) {
      m(v, 1, .2, .3, 1, 20, 10);
      v.smoothing = true;
    });
    cell(function(v) {
      v.alpha = .5;
    });
    cell(function(v) {
      v.alpha = .5;
      v.width = 150;
      v.smoothing = true;
    });
    cell(function(v) {
      v.blendMode = BlendMode.INVERT;
    });
    cell(function(v) {
      v.transform.colorTransform = new ColorTransform(.5, 1, .2, 1, 40, 0, 90, 0);
    });
    cell(function(v) {
      v.filters = [new BlurFilter(4, 4, 1)];
    });
    cell(function(v) {
      v.scrollRect = new Rectangle(20, 10, 60, 50);
    });
    cell(function(v) {
      var s = new Shape();
      s.graphics.beginFill(0);
      s.graphics.drawCircle(80, 70, 45);
      v.parent.addChild(s);
      v.mask = s;
    });
    cell(function(v) {
      v.parent.cacheAsBitmap = true;
      v.width = 150;
      v.smoothing = true;
    });
    cell(function(v) {
      v.deblocking = 2;
      v.blendMode = BlendMode.MULTIPLY;
    });
    cell(function(v) {
      rot(v, 45, .6);
      v.alpha = .7;
      v.smoothing = true;
    });
  }

  static function main()
    flash.Lib.current.addChild(new VideoTransforms());
}

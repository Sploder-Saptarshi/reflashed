// movie: swf=32 size=400:400 fps=30
import flash.display.*;
import flash.geom.*;

class BitmapTransforms extends Sprite {
  static var n = 0;

  function cell(tr:Bool, f:Bitmap->Void) {
    var c = new Sprite();
    c.x = 10 + (n % 5) * 200;
    c.y = 10 + Std.int(n / 5) * 160;
    n++;
    addChild(c);
    c.graphics.beginFill(0x305080);
    c.graphics.drawRect(0, 0, 190, 150);
    c.graphics.endFill();
    var bd = new BitmapData(128, 96, tr, 0xffffffff);
    bd.noise(5, 0, 255, 7, false);
    if (n % 2 == 0) bd.perlinNoise(20, 20, 3, 5, true, true, 7);
    if (tr) for (x in 0...128)
      for (y in 0...96)
        bd.setPixel32(x, y, (bd.getPixel32(x, y) & 0xffffff) | (x * 2) << 24);
    var v = new Bitmap(bd);
    v.x = 20;
    v.y = 20;
    c.addChild(v);
    f(v);
  }

  function m(v:Bitmap, a:Float, b:Float, c:Float, d:Float, x:Float, y:Float)
    v.transform.matrix = new Matrix(a, b, c, d, x, y);

  function rot(v:Bitmap, deg:Float, s:Float) {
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
    for (tr in [false, true]) {
      cell(tr, function(v) {});
      cell(tr, function(v) {
        v.width = 160;
        v.height = 120;
      });
      cell(tr, function(v) {
        v.width = 160;
        v.height = 120;
        v.smoothing = true;
      });
      cell(tr, function(v) {
        v.x = 20.5;
        v.y = 20.5;
      });
      cell(tr, function(v) {
        v.x = 20.5;
        v.y = 20.35;
        v.smoothing = true;
      });
      cell(tr, function(v) {
        v.width = 70;
        v.height = 50;
        v.smoothing = true;
      });
      cell(tr, function(v) {
        rot(v, 30, 1);
      });
      cell(tr, function(v) {
        rot(v, 30, 1);
        v.smoothing = true;
      });
      cell(tr, function(v) {
        rot(v, 180, 1.2);
        v.smoothing = true;
      });
      cell(tr, function(v) {
        m(v, 1, .2, .3, 1, 20, 10);
        v.smoothing = true;
      });
      cell(tr, function(v) {
        v.alpha = .5;
        v.width = 150;
        v.smoothing = true;
      });
      cell(tr, function(v) {
        v.parent.cacheAsBitmap = true;
        v.width = 150;
        v.smoothing = true;
      });
    }
  }

  static function main()
    flash.Lib.current.addChild(new BitmapTransforms());
}

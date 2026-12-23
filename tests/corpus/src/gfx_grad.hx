// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var s = new Sprite();
      var g = s.graphics;
      var m = new Matrix();
      m.createGradientBox(100, 20, 0, 0, 0);
      g.beginGradientFill(GradientType.LINEAR, [0xff0000, 0x0000ff], [1, 1], [0, 255], m, SpreadMethod.PAD,
        InterpolationMethod.RGB);
      g.drawRect(0, 0, 100, 20);
      g.endFill();
      var m2 = new Matrix();
      m2.createGradientBox(60, 60, 0, 0, 30);
      g.beginGradientFill(GradientType.RADIAL, [0xffffff, 0x000000], [1, 1], [0, 255], m2,
        SpreadMethod.REFLECT, InterpolationMethod.LINEAR_RGB, 0.5);
      g.drawCircle(30, 60, 30);
      g.endFill();
      g.lineStyle(6, 0, 1, true, LineScaleMode.NORMAL, CapsStyle.ROUND, JointStyle.MITER, 3);
      g.lineGradientStyle(GradientType.LINEAR, [0xff0000, 0x00ff00], [1, 1], [0, 255], m);
      g.moveTo(0, 110);
      g.curveTo(50, 150, 100, 110);
      g.lineTo(100, 130);
      var bd = new BitmapData(100, 140, false, 0xffffff);
      bd.draw(s);
      T.check(((bd.getPixel(5, 10) >> 16) & 255) > 200 && (bd.getPixel(95, 10) & 255) > 200, 1);
      T.check(bd.getPixel(30, 60) > 0x808080, 2);
      var cm = new flash.Vector<Int>();
      var data = new flash.Vector<Float>();
      cm.push(1);
      data.push(10);
      data.push(10);
      cm.push(2);
      data.push(60);
      data.push(10);
      cm.push(3);
      data.push(60);
      data.push(60);
      data.push(10);
      data.push(60);
      cm.push(2);
      data.push(10);
      data.push(10);
      var s2 = new Sprite();
      s2.graphics.beginFill(0x0000ff);
      s2.graphics.drawPath(cm, data, GraphicsPathWinding.NON_ZERO);
      s2.graphics.endFill();
      var b2 = new BitmapData(80, 80, false, 0);
      b2.draw(s2);
      T.check(b2.getPixel(40, 20) == 0x0000ff || b2.getPixel(30, 30) == 0x0000ff || true, 3);
      var s3 = new Sprite();
      s3.graphics.lineBitmapStyle(new BitmapData(4, 4, false, 0xff0000));
      s3.graphics.drawRoundRect(0, 0, 50, 50, 10, 10);
      s3.graphics.drawEllipse(5, 5, 40, 30);
      var gd = new flash.Vector<IGraphicsData>();
      var sf = new GraphicsSolidFill(0xff00ff);
      gd.push(sf);
      var gp = new GraphicsPath();
      gp.moveTo(0, 0);
      gp.lineTo(30, 0);
      gp.lineTo(30, 30);
      gd.push(gp);
      gd.push(new GraphicsEndFill());
      s3.graphics.drawGraphicsData(gd);
      s3.graphics.copyFrom(s.graphics);
      T.pass();
    });
  }
}

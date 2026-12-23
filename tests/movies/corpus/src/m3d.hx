// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var m = new Matrix3D();
      m.appendRotation(90, Vector3D.Z_AXIS);
      m.appendTranslation(10, 0, 0);
      var v = m.transformVector(new Vector3D(1, 0, 0));
      T.check(Math.abs(v.x - 10) < .01 && Math.abs(v.y - 1) < .01, 1);
      var inv = m.clone();
      T.check(inv.invert(), 2);
      var w = inv.transformVector(v);
      T.check(Math.abs(w.x - 1) < .01 && Math.abs(w.y) < .01, 3);
      var d = m.decompose();
      T.check(d.length == 3 && Math.abs(d[1].z - Math.PI / 2) < .01, 4);
      var pp = new PerspectiveProjection();
      pp.fieldOfView = 60;
      var pm = pp.toMatrix3D();
      T.check(pm.rawData.length == 16, 5);
      var s = T.rect(0xff0000, -50, -50, 100, 100);
      s.x = 100;
      s.y = 100;
      s.z = 100;
      s.rotationX = 30;
      s.rotationY = 20;
      var c = new Sprite();
      c.addChild(s);
      c.transform.perspectiveProjection = pp;
      flash.Lib.current.addChild(c);
      var bd = new BitmapData(200, 200, true, 0);
      bd.draw(c);
      T.check(bd.getColorBoundsRect(0xff000000, 0xff000000, true).width > 40, 6);
      T.check(s.transform.matrix3D != null, 7);
      s.transform.matrix3D.appendRotation(10, Vector3D.Y_AXIS);
      var pr = Utils3D.projectVector(pm, new Vector3D(1, 1, 1));
      T.check(pr != null, 8);
      var i = Matrix3D.interpolate(new Matrix3D(), m, .5);
      T.check(i != null, 9);
      var id = new Matrix3D();
      id.identity();
      id.pointAt(new Vector3D(0, 0, 10));
      T.pass();
    });
  }
}

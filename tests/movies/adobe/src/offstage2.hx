// movie: name=matrix9 swf=9 size=400:400 fps=24 defs=fdb
// movie: name=matrix10 swf=10 size=400:400 fps=24 defs=fdb
import flash.display.*;
import flash.Lib;
import flash.geom.*;

class Main {
  static var n = 0;

  static function mk() {
    var s = new Shape();
    s.graphics.beginFill(0);
    s.graphics.drawRect(50, 50, 50, 50);
    return s;
  }

  static function t(w:String) {
    var a = mk();
    a.x = 30;
    Lib.trace(w
      + " off x "
      + a.x
      + " "
      + a.transform.matrix
      + " "
      + a.localToGlobal(new Point(1, 1))
      + a.getBounds(Lib.current));
    a.scaleX = 2;
    Lib.trace("scale " + a.scaleX + a.transform.matrix + " w" + a.width);
    a.transform.matrix = new Matrix(3, 0, 0, 3, 7, 7);
    Lib.trace("m " + a.x + a.transform.matrix + a.localToGlobal(new Point(1, 1)));
    var c = new Sprite();
    c.addChild(a);
    Lib.trace("in sprite " + a.localToGlobal(new Point(1, 1)) + a.getBounds(c) + c.width);
    Lib.current.addChild(c);
    Lib.trace("on "
      + a.localToGlobal(new Point(1, 1))
      + a.getBounds(c)
      + c.width
      + " "
      + a.hitTestPoint(180, 180, true)
      + a.hitTestPoint(180, 180, false));
  }

  static function main() {
    t("f0");
    Lib.current.addEventListener("enterFrame", function(_) {
      n++;
      if (n == 3) {
        t("f3");
        Lib.trace("pasted");
      }
    });
  }
}

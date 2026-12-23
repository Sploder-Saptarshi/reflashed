// movie: name=offstage9 swf=9 size=400:400 fps=24 defs=fdb
// movie: name=offstage11 swf=11 size=400:400 fps=24 defs=fdb
import flash.display.*;
import flash.Lib;
import flash.geom.*;

class Main {
  static var n = 0;

  static function p(o:DisplayObject, s:String) {
    var r = "";
    for (x in [10, 20, 25, 30, 40, 50, 60, 75, 90, 110, 150, 190])
      r += o.hitTestPoint(x, x, true) ? "1" : "0";
    r += " ";
    for (x in [10, 20, 25, 30, 40, 50, 60, 75, 90, 110, 150, 190, 210, 410])
      r += o.hitTestPoint(x, x, false) ? "1" : "0";
    var q = mk();
    q.x = 30;
    r += " o" + o.hitTestObject(q);
    q.x = 60;
    r += o.hitTestObject(q);
    q = mk();
    q.x = -49;
    r += o.hitTestObject(q);
    q.x = -51;
    r += o.hitTestObject(q);
    var g = o.globalToLocal(new Point(10, 20)),
      l = o.localToGlobal(new Point(10, 20));
    r += " " + g + l + o.getBounds(Lib.current) + o.getBounds(o);
    flash.Lib.trace(s + " " + r);
  }

  static function mk() {
    var s = new Shape();
    s.graphics.beginFill(0);
    s.graphics.drawRect(50, 50, 50, 50);
    return s;
  }

  static function main() {
    var a = mk();
    p(a, "off");
    var c = new Sprite();
    var b = mk();
    c.scaleX = 2;
    c.addChild(b);
    p(b, "child off");
    p(c, "parent off");
    var d = mk();
    Lib.current.addChild(d);
    p(d, "on");
    Lib.current.removeChild(d);
    p(d, "removed");
    d.scaleX = d.scaleY = 0.5;
    p(d, "scaled");
    d.rotation = 30;
    p(d, "rot");
    flash.Lib.trace("pasted");
  }
}

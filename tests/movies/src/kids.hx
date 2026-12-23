// movie: swf=11.8 size=320:240 fps=12 defs=native-trace
import flash.display.*;

// many children in one container: the time of building and clearing it in several ways, and a checksum of the
// order after random changes
class Kids {
  static function tr(s:String)
    flash.Lib.trace(s);

  static function time(name:String, n:Int, f:Sprite->Array<Shape>->Void) {
    var s = new Sprite(), a = [for (i in 0...n) new Shape()];
    if (name.indexOf("add") < 0) for (x in a)
      s.addChild(x);
    s.numChildren;
    var t = flash.Lib.getTimer();
    f(s, a);
    tr("time\t" + name + "\t" + n + "\t" + (flash.Lib.getTimer() - t) + "\tleft " + s.numChildren);
  }

  static function main() {
    for (n in [2000, 6000]) {
      time("remove last", n, function(s, a) while (s.numChildren > 0)
        s.removeChildAt(s.numChildren - 1));
      time("remove first", n, function(s, a) while (s.numChildren > 0)
        s.removeChildAt(0));
      time("removeChild", n, function(s, a) for (x in a)
        s.removeChild(x));
      time("removeChildren", n, function(s, a) s.removeChildren());
      time("add", n, function(s, a) for (x in a)
        s.addChild(x));
      time("add, count", n, function(s, a) for (x in a) {
        s.addChild(x);
        s.numChildren;
      });
      time("addAt 0", n, function(s, a) for (x in a)
        s.addChildAt(x, 0));
      time("to top", n >> 2, function(s, a) for (i in 0...n >> 2)
        s.setChildIndex(s.getChildAt(0), s.numChildren - 1));
    }
    var r = 7, rnd = function(n:Int) {
      r = (r * 1103515245 + 12345) & 0x7fffffff;
      return (r >> 8) % n;
    };
    for (round in 0...40) {
      var s = new Sprite(), o = new Sprite(), all:Array<DisplayObject> = [], h = 0;
      for (i in 0...60) {
        var x:DisplayObject = switch (i % 4) {
          case 0: new Sprite();
          case 1: new flash.text.TextField();
          case 2: new Bitmap();
          default: new Shape();
        };
        x.name = "k" + i;
        all.push(x);
        if (i % 3 > 0) s.addChild(x);
      }
      if (round % 2 == 1) flash.Lib.current.addChild(s);
      for (k in 0...400) {
        var x = all[rnd(60)], n = s.numChildren;
        try
          switch (rnd(12)) {
            case 0: s.addChild(x);
            case 1: s.addChildAt(x, rnd(n + 1));
            case 2: s.removeChild(x);
            case 3: s.removeChildAt(rnd(n + 2) - 1);
            case 4: s.swapChildren(x, all[rnd(60)]);
            case 5: s.swapChildrenAt(rnd(n), rnd(n));
            case 6: s.setChildIndex(x, rnd(n));
            case 7: o.addChild(x);
            case 8: o.removeChildAt(0);
            case 9: h = h * 31 + s.getChildIndex(x);
            case 10:
              var c = s.getChildByName(x.name);
              h = h * 31 + (c == null ? 5 : 9);
            default: if (n > 45) s.removeChildren(rnd(n), n - 1);
              else
                s.contains(x);
          } catch (e:Dynamic)
          h = h * 31 + Std.string(e).length;
        h = h * 31 + s.numChildren;
        if (k % 3 == 0) for (i in 0...s.numChildren)
          h = h * 31 + Std.parseInt(s.getChildAt(i).name.substr(1));
        for (i in 0...o.numChildren)
          h = h * 31 + Std.parseInt(o.getChildAt(i).name.substr(1));
      }
      if (s.parent != null) s.parent.removeChild(s);
      tr("order\t" + round + "\t" + StringTools.hex(h, 8));
    }
    tr("done");
  }
}

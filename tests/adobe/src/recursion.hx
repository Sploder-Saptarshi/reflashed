// movie: swf=26 size=400:400 fps=24 defs=fdb
class Main extends flash.display.Sprite {
  static var d = 0;

  static function a(n:Int):Int {
    d++;
    return a(n + 1) + 1;
  }

  static function b(n:Float, s:String, o:Dynamic):Dynamic {
    d++;
    var x = n * 2, y = x + 1, z = y * x, w = z - n;
    var q = b(x, s + "", o);
    return q + x + y + z + w;
  }

  function c(o:Dynamic):Dynamic {
    d++;
    return o.c(o);
  }

  static function e(f:Dynamic):Dynamic {
    d++;
    return f(f);
  }

  static function g(n:Int):Int {
    d++;
    try {
      return g(n + 1) + 1;
    } catch (x:String) {
      return 0;
    }
  }

  static function run(n:String, f:Void->Void) {
    d = 0;
    try
      f()
    catch (x:Dynamic) {
      trace2(n + " " + Std.string(x).substr(0, 18));
      trace3(n + (d > 300 ? " deep" : " shallow " + d));
    }
  }

  static function trace2(s:String)
    flash.Lib.trace(s);

  static function trace3(s:String)
    flash.Lib.trace(s);

  public function toString2() {
    return Std.string(this);
  }

  static function main() {
    var m = new Main();
    run("static", function() a(0));
    run("locals", function() b(1, "a", {}));
    run("dynamic", function() m.c(m));
    run("closure", function() e(e));
    run("try", function() g(0));
    run("sort", function() {
      var arr = [3, 2, 1];
      function k(x:Int, y:Int) {
        d++;
        arr.copy().sort(k);
        return 0;
      }
      arr.sort(k);
    });
    flash.Lib.trace("pasted");
  }
}

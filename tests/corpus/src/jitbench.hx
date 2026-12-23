// movie: swf=11.8 size=320:240 fps=30
// JIT speed benchmark (not in the pass corpus list unless built): call-heavy AS3 (method calls, closures,
// floats, arrays, fields). Time it with UNTIL=1 (jit=0 vs jit=1)
class V {
  public var x:Float;
  public var y:Float;

  public function new(x:Float, y:Float) {
    this.x = x;
    this.y = y;
  }

  public function add(o:V):V {
    return new V(x + o.x, y + o.y);
  }

  public function dot(o:V):Float {
    return x * o.x + y * o.y;
  }
}

class Main {
  static function fib(n:Int):Int {
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
  }

  static function main() {
    T.start();
    T.guard(function() {
      T.check(fib(28) == 317811, 1);
      var a = new V(1, 2), b = new V(0.5, 0.25), s = 0.;
      for (i in 0...1500000) {
        a = a.add(b);
        s += a.dot(b);
      }
      T.check(s > 0, 2);
      var arr:Array<Float> = [];
      for (i in 0...60000)
        arr.push(Math.sin(i) * i);
      var t = 0.;
      for (k in 0...30)
        for (x in arr)
          t += x * 0.5;
      T.check(t != 0, 3);
      var f = function(x:Int):Int {
        return x * 3 + 1;
      };
      var q = 0;
      for (i in 0...3000000)
        q = (q + f(i)) & 0xffff;
      T.check(q != -1, 4);
      T.pass();
    });
  }
}

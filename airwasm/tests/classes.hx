// JIT test: classes, inheritance, virtual and interface calls, statics, getters/setters, closures
interface Shape { function area():Float; }
class Base { public var id:Int; public static var count = 0; public function new(id) { this.id = id; count++; } public function name():String return "base" + id; }
class Rect extends Base implements Shape { var w:Float; var h:Float; public function new(w, h) { super(1); this.w = w; this.h = h; }
  public function area() return w * h; override public function name() return "rect" + super.name(); }
class Circle extends Base implements Shape { var r:Float; public function new(r) { super(2); this.r = r; } public function area() return 3.0 * r * r;
  public var diameter(get, set):Float; function get_diameter() return r * 2; function set_diameter(d:Float) { r = d / 2; return d; } }
class Main {
  public static function run():String {
    var out = [];
    var shapes:Array<Shape> = [];
    for (i in 0...20) shapes.push(i % 3 == 0 ? cast new Rect(i, 2) : cast new Circle(i * 0.5));
    var tot = 0.0; for (s in shapes) tot += s.area();
    out.push("area " + tot);
    var bases:Array<Base> = [new Rect(1, 1), new Circle(1), new Base(7)];
    out.push([for (b in bases) b.name()].join(","));
    var c = new Circle(3); c.diameter = 10; out.push("d " + c.diameter + " a " + c.area());
    out.push("count " + Base.count);
    var adders = [for (k in 0...5) function(x:Int) return x + k];
    var acc = 0; for (f in adders) acc = f(acc); out.push("closures " + acc);
    return out.join(" | ");
  }
  static function main() {}
}

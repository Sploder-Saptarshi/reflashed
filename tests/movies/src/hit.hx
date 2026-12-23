// movie: swf=11 size=200:100 fps=12
// Where a click counts: only on the drawn shape, not near it (AIR for phones takes one up to 40 pixels off).
// A click
// 6 pixels outside the circle's corner side, in the bounding box, and one just outside the square
// (tests/player/keyboard.spec.ts).
import flash.display.*;

class Main {
  static function main() {
    function shape(n:String, x:Float, f:Graphics->Void) {
      var s = new Sprite();
      s.name = n;
      s.graphics.beginFill(0xff);
      f(s.graphics);
      s.x = x;
      s.y = 20;
      flash.Lib.current.addChild(s);
    }
    shape("circle", 20, function(g) g.drawEllipse(0, 0, 60, 60));
    shape("square", 120, function(g) g.drawRect(0, 0, 40, 40));
    flash.Lib.current.stage.addEventListener("click",
      function(e) untyped __global__["trace"]("hit "
        + (Std.isOfType(e.target, Stage) ? "stage" : e.target.name)));
    untyped __global__["trace"]("end");
  }
}

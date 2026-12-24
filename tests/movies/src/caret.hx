// movie: swf=11 size=320:160 fps=1 colour=ffffff
// Two empty input fields, for the caret (tests/player/keyboard.spec.ts). One frame a second: the caret does
// not wait for frames.
import flash.text.*;

class Main {
  static function main() {
    for (i in 0...2) {
      var t = new TextField();
      t.type = TextFieldType.INPUT;
      t.border = true;
      t.x = 20;
      t.y = 20 + i * 60;
      t.width = 260;
      t.height = 40;
      t.defaultTextFormat = new TextFormat("_sans", 24);
      flash.Lib.current.addChild(t);
    }
    untyped __global__["trace"]("end");
  }
}

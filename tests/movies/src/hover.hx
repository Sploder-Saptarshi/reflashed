// movie: swf=11.2 size=320:240 fps=30
import flash.display.*;
import flash.events.*;
import flash.text.*;

class Main extends Sprite {
  var tf:TextField;
  var n = 0;

  public function new() {
    super();
    var b = new Sprite();
    b.graphics.beginFill(0x3366cc);
    b.graphics.drawRect(0, 0, 100, 60);
    b.graphics.endFill();
    b.x = 20;
    b.y = 60;
    b.buttonMode = true;
    b.useHandCursor = true;
    addChild(b);
    var t = new TextField();
    t.type = TextFieldType.INPUT;
    t.border = true;
    t.x = 160;
    t.y = 60;
    t.width = 140;
    t.height = 24;
    addChild(t);
    var s = new Sprite();
    s.graphics.beginFill(0x22aa22);
    s.graphics.drawRect(0, 0, 100, 40);
    s.graphics.endFill();
    s.x = 20;
    s.y = 150;
    addChild(s);
    tf = new TextField();
    tf.x = 10;
    tf.y = 5;
    tf.width = 300;
    tf.height = 40;
    tf.multiline = true;
    addChild(tf);
    var st = flash.Lib.current.stage;
    st.addEventListener(MouseEvent.MOUSE_MOVE, function(e) {
      tf.text = 'move ' + Std.int(e.stageX) + ',' + Std.int(e.stageY) + ' btn=' + e.buttonDown;
    });
    st.addEventListener(MouseEvent.MOUSE_UP, function(e) {
      tf.text = 'UP ' + Std.int(e.stageX) + ',' + Std.int(e.stageY);
    });
    st.addEventListener(MouseEvent.RIGHT_MOUSE_DOWN, function(e) {
      tf.text = 'RIGHT DOWN ' + (++n);
    });
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

// movie: swf=11.8 size=320:240 fps=30
class Main extends flash.display.Sprite {
  var wheel = 0;
  var t = new flash.text.TextField();
  var tf = new flash.text.TextField();

  public function new() {
    super();
    tf.type = flash.text.TextFieldType.INPUT;
    tf.border = true;
    tf.background = true;
    tf.backgroundColor = 0xffffcc;
    tf.x = 10;
    tf.y = 10;
    tf.width = 300;
    tf.height = 30;
    var fm = new flash.text.TextFormat("Arial", 20, 0x000000);
    tf.defaultTextFormat = fm;
    addChild(tf);
    t.x = 10;
    t.y = 60;
    t.width = 300;
    t.height = 60;
    t.multiline = true;
    t.defaultTextFormat = new flash.text.TextFormat("Courier New", 16, 0x0000aa);
    addChild(t);
    var s = new flash.text.TextField();
    s.x = 10;
    s.y = 130;
    s.width = 300;
    s.height = 30;
    s.defaultTextFormat = new flash.text.TextFormat("Times New Roman", 18, 0x00aa00, true, true);
    s.text = "Serif bold italic";
    addChild(s);
    flash.Lib.current.stage.focus = tf;
    flash.Lib.current.stage.addEventListener(flash.events.MouseEvent.MOUSE_WHEEL,
      function(e:flash.events.MouseEvent) {
        wheel += e.delta;
        upd();
      });
    tf.addEventListener(flash.events.Event.CHANGE, function(_) {
      upd();
    });
    upd();
  }

  function upd() {
    t.text = "typed=" + tf.text + "\nwheel=" + wheel;
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

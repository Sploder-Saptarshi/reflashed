// movie: swf=11 size=320:240 fps=12
class Main extends flash.display.Sprite {
  public function new() {
    super();
    graphics.beginFill(0xcc2222);
    graphics.drawRect(0, 0, 320, 240);
    graphics.endFill();
    var st = flash.Lib.current.stage;
    st.addEventListener(flash.events.KeyboardEvent.KEY_DOWN, function(e:flash.events.KeyboardEvent) {
      graphics.beginFill(e.keyCode == 66 ? 0x2222cc : 0x22aa22);
      graphics.drawRect(0, 0, 320, 240);
      graphics.endFill();
    });
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

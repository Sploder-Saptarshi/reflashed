// movie: swf=11 size=320:240 fps=12
class Main extends flash.display.Sprite {
  public function new() {
    super();
    graphics.beginFill(0xcc2222);
    graphics.drawRect(0, 0, 320, 240);
    graphics.endFill();
    flash.Lib.current.stage.addEventListener(flash.events.MouseEvent.MOUSE_DOWN, function(e) {
      graphics.beginFill(0x22aa22);
      graphics.drawRect(60, 60, 200, 120);
      graphics.endFill();
    });
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

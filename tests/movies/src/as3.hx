// movie: swf=11 size=320:240 fps=12
class Main extends flash.display.Sprite {
  public function new() {
    super();
    graphics.beginFill(0xff8800);
    graphics.drawRect(20, 20, 200, 100);
    graphics.endFill();
    graphics.beginFill(0x2244ff);
    graphics.drawRect(100, 90, 150, 100);
    graphics.endFill();
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

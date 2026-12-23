class Main extends flash.display.Sprite {
  public function new() {
    super();
    graphics.beginFill(0xff8800); graphics.drawRect(20,20,200,100); graphics.endFill();
    var c = 0x2244ff;
    try { throw "boom"; } catch (e:Dynamic) { c = 0x22aa44; }
    graphics.beginFill(c); graphics.drawRect(100,90,150,100); graphics.endFill();
  }
  static function main() { flash.Lib.current.addChild(new Main()); }
}

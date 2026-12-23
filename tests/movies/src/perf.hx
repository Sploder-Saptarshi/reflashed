// movie: swf=11 size=320:240 fps=60
class Main extends flash.display.Sprite {
  var n = 0;
  var items:Array<flash.display.Sprite> = [];

  public function new() {
    super();
    for (i in 0...20) {
      var s = new flash.display.Sprite();
      s.graphics.beginFill(0x1000 * i * 3 + 0x2040ff);
      s.graphics.drawCircle(0, 0, 14 + i);
      s.graphics.endFill();
      s.x = 160;
      s.y = 120;
      addChild(s);
      items.push(s);
    }
    addEventListener(flash.events.Event.ENTER_FRAME, function(e) {
      n++;
      for (i in 0...items.length) {
        var s = items[i];
        var a = n * 0.05 + i * 0.3;
        s.x = 160 + Math.cos(a) * (40 + i * 5);
        s.y = 120 + Math.sin(a * 1.3) * (30 + i * 4);
      }
    });
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

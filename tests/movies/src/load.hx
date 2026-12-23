// movie: swf=11 size=320:240 fps=12
class Main extends flash.display.Sprite {
  public function new() {
    super();
    graphics.beginFill(0xcc2222);
    graphics.drawRect(0, 0, 320, 240);
    graphics.endFill();
    var l = new flash.net.URLLoader();
    l.addEventListener(flash.events.Event.COMPLETE, function(e) {
      var s:String = l.data;
      var c = (s == "hello-from-host") ? 0x22aa22 : 0x2222cc;
      graphics.beginFill(c);
      graphics.drawRect(0, 0, 320, 240);
      graphics.endFill();
    });
    l.addEventListener(flash.events.IOErrorEvent.IO_ERROR, function(e) {
      graphics.beginFill(0xcccc22);
      graphics.drawRect(0, 0, 320, 240);
      graphics.endFill();
    });
    l.load(new flash.net.URLRequest("data.txt"));
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

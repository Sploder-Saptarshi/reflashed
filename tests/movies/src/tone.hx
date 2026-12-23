// movie: swf=11 size=320:240 fps=12
class Main extends flash.display.Sprite {
  var ph = 0.0;

  public function new() {
    super();
    graphics.beginFill(0x22aa22);
    graphics.drawRect(0, 0, 320, 240);
    graphics.endFill();
    var s = new flash.media.Sound();
    s.addEventListener(flash.events.SampleDataEvent.SAMPLE_DATA, function(e:flash.events.SampleDataEvent) {
      for (i in 0...2048) {
        var v = Math.sin(ph) * 0.3;
        ph += 2 * Math.PI * 440 / 44100;
        e.data.writeFloat(v);
        e.data.writeFloat(v);
      }
    });
    s.play();
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

// movie: swf=11.8 size=320:240 fps=30
@:sound("assets/tone.mp3") class Tone extends flash.media.Sound {}
@:file("assets/tone.mp3") class ToneBytes extends flash.utils.ByteArray {}

class Main extends flash.display.Sprite {
  var t = new flash.text.TextField();

  public function new() {
    super();
    graphics.beginFill(0x2222aa);
    graphics.drawRect(0, 0, 320, 240);
    graphics.endFill();
    var mode = flash.Lib.current.loaderInfo.parameters.mode;
    var s:flash.media.Sound;
    var log = "";
    if (mode == "lcd") {
      s = new flash.media.Sound();
      var b = new ToneBytes();
      try {
        s.loadCompressedDataFromByteArray(b, b.length);
        log += "lcd ok len=" + s.length;
      } catch (e:Dynamic) {
        log += "lcd err " + e;
      }
    } else {
      s = new Tone();
      log += "emb len=" + s.length;
    }
    var ch = s.play(0, 3);
    log += " ch=" + (ch != null);
    t.width = 320;
    t.height = 100;
    t.textColor = 0xffffff;
    t.text = log;
    addChild(t);
    trace(log);
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

// movie: swf=11 size=550:400 fps=2
// For tests/player/sound.spec.ts: a sound that needs no script, under pictures that take longer to paint than the player
// has sound ahead.
class Main extends flash.display.Sprite {
  static inline var SAMPLES = 44100;

  public function new() {
    super();
    var samples = new flash.utils.ByteArray();
    samples.endian = flash.utils.Endian.LITTLE_ENDIAN;
    for (i in 0...SAMPLES) samples.writeFloat(Math.sin(2 * Math.PI * 440 * i / 44100) * 0.3);
    samples.position = 0;
    var sound = new flash.media.Sound();
    sound.loadPCMFromByteArray(samples, SAMPLES, "float", false, 44100);
    sound.play(0, 1000);

    var circles = new flash.display.Shape(), g = circles.graphics;
    for (i in 0...500) {
      g.beginFill(i * 7919, 0.5);
      g.drawCircle(275 + 150 * Math.cos(i), 200 + 100 * Math.sin(i), 100);
      g.endFill();
    }
    addChild(circles);
    addEventListener("enterFrame", function(_) circles.x = circles.x == 0 ? 1 : 0);
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

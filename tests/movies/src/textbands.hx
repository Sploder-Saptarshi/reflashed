// movie: swf=11.8 size=700:600 fps=30 colour=ffffff
// A field of text that runs off the bottom of the stage, painted again and again: reflashed_mt.wasm paints it in bands
import flash.text.TextField;

@:font("assets/DejaVuSans.ttf") class EmbF extends flash.text.Font {}

class Main extends flash.display.Sprite {
  var frames = 0;

  public function new() {
    super();
    // embedded and "advanced": the glyphs of such a field are painted from distance fields, as one fill
    flash.text.Font.registerFont(EmbF);
    var field = new TextField();
    field.antiAliasType = flash.text.AntiAliasType.ADVANCED;
    var format = new flash.text.TextFormat("DejaVu Sans", 30, 0x204060);
    // far enough apart that the images of two lines do not meet: those are painted by one thread
    format.leading = 30;
    field.defaultTextFormat = format;
    field.embedFonts = true;
    // more lines than the stage shows: the images of the glyphs below it are never made
    field.text = [for (i in 0...30) "The quick brown fox jumps over the lazy dog"].join("\n");
    field.width = 700;
    field.height = 1200;
    addChild(field);
    addEventListener(flash.events.Event.ENTER_FRAME, function(_) {
      // the last picture stays white, so that two players can be compared
      stage.color = ++frames < 30 && frames % 2 == 1 ? 0xefefef : 0xffffff;
      if (frames == 32) untyped __global__["trace"]("shown");
    });
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

// movie: swf=11 size=320:240 fps=12

// Device text in scripts that the font asked for has no glyphs for. Green when each character is drawn as itself
// and takes a full width, and Latin text has the size that Flash Player gives it.
class Main {
  static inline var SIZE = 40;

  static function field(text:String, font:String):flash.text.TextField {
    var t = new flash.text.TextField();
    t.autoSize = flash.text.TextFieldAutoSize.LEFT;
    t.defaultTextFormat = new flash.text.TextFormat(font, SIZE);
    t.text = text;
    return t;
  }

  static function picture(text:String, font:String):flash.display.BitmapData {
    var bitmap = new flash.display.BitmapData(SIZE * 2, SIZE * 2, false, 0xffffff);
    bitmap.draw(field(text, font));
    return bitmap;
  }

  static function main() {
    var wrong = [];
    // two characters of Chinese, Japanese and Korean: as missing glyphs they would look the same
    for (pair in ["中国", "あい", "한글"]) {
      for (font in ["_sans", "SimSun"]) {
        var one = picture(pair.charAt(0), font), other = picture(pair.charAt(1), font);
        if (one.compare(other) == cast 0)
          wrong.push("same " + pair + " " + font);
        var width = field(pair, font).textWidth;
        if (Math.abs(width - 2 * SIZE) > 2)
          wrong.push("width " + width + " " + pair + " " + font);
      }
    }
    // Arial's metrics, as Flash Player on Windows lays it out: each advance and the line's height in whole pixels
    var latin = field("The quick brown fox WAVE To 1234567890", "_sans");
    latin.defaultTextFormat = new flash.text.TextFormat("_sans", 12);
    latin.text = latin.text;
    latin.setTextFormat(latin.defaultTextFormat);
    if (latin.textWidth != 237 || latin.textHeight != 14)
      wrong.push("layout " + latin.textWidth + "x" + latin.textHeight);
    trace(wrong);
    var stage = flash.Lib.current;
    stage.graphics.beginFill(wrong.length == 0 ? 0x00ff00 : 0xff0000);
    stage.graphics.drawRect(0, 0, 320, 240);
    var shown = field("Loading...正在加载 日本語 한국어", "_sans");
    shown.y = 10;
    stage.addChild(shown);
  }
}

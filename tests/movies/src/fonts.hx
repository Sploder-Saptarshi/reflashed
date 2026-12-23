// movie: swf=11 size=640:480 fps=12
@:font("assets/DejaVuSans.ttf") class EmbF extends flash.text.Font {}

class Main extends flash.display.Sprite {
  var yy = 4;

  function tf(txt:String, font:String, size:Int, ?bold = false, ?italic = false, ?html = false, ?ls = 0.0,
      ?w = 300, ?emb = false, ?multi = false, ?x = 4, ?h = 0) {
    var t = new flash.text.TextField();
    t.x = x;
    t.y = yy;
    t.width = w;
    t.multiline = multi;
    t.wordWrap = multi;
    t.embedFonts = emb;
    t.autoSize = flash.text.TextFieldAutoSize.LEFT;
    var f = new flash.text.TextFormat(font, size, 0x000000, bold, italic);
    f.letterSpacing = ls;
    t.defaultTextFormat = f;
    if (html) t.htmlText = txt else
      t.text = txt;
    addChild(t);
    yy += Std.int(t.height) + 1;
  }

  public function new() {
    super();
    flash.text.Font.registerFont(EmbF);
    var s = "The quick brown fox jumps. WAVE Typo 1234";
    tf(s, "_sans", 12);
    tf(s, "_serif", 12);
    tf(s, "_typewriter", 12);
    tf(s, "Arial", 16);
    tf(s, "Arial", 16, true, true);
    tf(s, "Times New Roman", 16);
    tf(s, "Courier New", 14);
    tf(s, "Verdana", 11);
    tf(s, "Arial", 24, false, false, false, 2.0);
    tf("<b>Bold</b> <i>ital</i> <font color='#ff0000' size='18'>red18</font> <u>under</u> normal", "Arial",
      14, false, false, true);
    tf("Wrapped paragraph of text that should break across several lines at the width given here, testing word wrapping and line height.",
      "Arial", 13, false, false, false, 0, 260, false, true);
    tf(s, "DejaVu Sans", 16, false, false, false, 0, 300, true);
    tf(s, "DejaVu Sans", 11, false, false, false, 0, 300, true);
    var t = new flash.text.TextField();
    t.x = 330;
    t.y = 4;
    t.width = 300;
    t.height = 22;
    t.type = flash.text.TextFieldType.INPUT;
    t.border = true;
    t.text = "Input Arial 14 AWAY";
    t.defaultTextFormat = new flash.text.TextFormat("Arial", 14);
    t.text = "Input Arial 14 AWAY";
    addChild(t);
    var u = new flash.text.TextField();
    u.x = 330;
    u.y = 40;
    u.width = 300;
    u.height = 60;
    u.multiline = true;
    u.wordWrap = true;
    u.border = true;
    u.defaultTextFormat = new flash.text.TextFormat("Times New Roman", 18, 0, null, null, null, null, null,
      flash.text.TextFormatAlign.RIGHT);
    u.text = "Right-aligned serif\nsecond line fi fl ffi";
    addChild(u);
    var c = new flash.text.TextField();
    c.x = 330;
    c.y = 110;
    c.width = 300;
    c.height = 30;
    c.defaultTextFormat = new flash.text.TextFormat("Arial", 20, 0, null, null, null, null, null,
      flash.text.TextFormatAlign.CENTER);
    c.text = "Centered Arial 20";
    addChild(c);
    // static-like shape text sizes
    for (i in 0...6) {
      var q = new flash.text.TextField();
      q.x = 330;
      q.y = 150 + i * 30;
      q.width = 300;
      q.height = 28;
      q.defaultTextFormat = new flash.text.TextFormat("Arial", 8 + i * 3);
      q.text = "Size " + (8 + i * 3) + " Hamburgefonstiv";
      addChild(q);
    }
  }

  static function main() {
    flash.Lib.current.addChild(new Main());
  }
}

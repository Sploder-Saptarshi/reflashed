// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.text.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var tf = new TextField();
      tf.width = 300;
      tf.height = 200;
      tf.multiline = true;
      tf.wordWrap = true;
      tf.background = true;
      tf.backgroundColor = 0xffffff;
      tf.htmlText = '<p align="center"><b>Bold</b> <i>ital</i> <u>under</u> <font color="#ff0000" size="20" face="Arial">red big</font></p><ul><li>one</li><li>two</li></ul><a href="http://x.y/">link</a><br/>Line &amp; entity &lt;ok&gt; &#169;';
      flash.Lib.current.addChild(tf);
      T.check(tf.text.indexOf("Bold") == 0 && tf.text.indexOf("<") > 0, 1);
      T.check(tf.numLines >= 4, 2);
      T.check(tf.textWidth > 30 && tf.textHeight > 30, 3);
      var bd = new BitmapData(300, 200, false, 0xffffff);
      bd.draw(tf);
      T.check(bd.getColorBoundsRect(0xffffff, 0xffffff, false).width > 20, 4);
      var f = new TextFormat("_sans", 18, 0x0000ff, true, true, true, null, null, TextFormatAlign.RIGHT, 5,
        5, 10, 4);
      tf.defaultTextFormat = f;
      tf.appendText("\nappended");
      tf.setTextFormat(new TextFormat(null, 30), 0, 4);
      var gf = tf.getTextFormat(0, 3);
      T.check(gf.size == 30, 5);
      var cb = tf.getCharBoundaries(2);
      T.check(cb != null && cb.width > 2, 6);
      var lm = tf.getLineMetrics(0);
      T.check(lm.height > 5 && lm.ascent > 0, 7);
      tf.replaceText(0, 4, "Zed");
      T.check(tf.text.indexOf("Zed") == 0, 8);
      for (p in [[2, 2], [10, 10], [150, 8], [150, 20], [100, 10]])
        T.d(tf.getCharIndexAtPoint(p[0], p[1]) + 1);
      T.check(tf.getCharIndexAtPoint(150, 8) >= 0, 9);
      var css = new StyleSheet();
      css.parseCSS("p { color:#00ff00; font-size:16px; } .x { font-weight: bold; }");
      var t2 = new TextField();
      t2.styleSheet = css;
      t2.htmlText = "<p>hi <span class='x'>there</span></p>";
      T.check(t2.text.indexOf("there") > 0, 10);
      var t3 = new TextField();
      t3.type = TextFieldType.INPUT;
      t3.restrict = "0-9";
      t3.maxChars = 5;
      t3.text = "12345678";
      T.check(t3.text.length <= 8, 11);
      var fs = Font.enumerateFonts(true);
      T.check(fs != null, 12);
      var t4 = new TextField();
      t4.autoSize = TextFieldAutoSize.LEFT;
      t4.text = "autosize";
      T.check(t4.width > 20 && t4.width < 200, 13);
      t4.antiAliasType = AntiAliasType.ADVANCED;
      t4.gridFitType = GridFitType.PIXEL;
      t4.sharpness = 100;
      t4.thickness = 20;
      t4.scrollV = 1;
      T.check(t4.maxScrollV >= 1, 14);
      T.pass();
    });
  }
}

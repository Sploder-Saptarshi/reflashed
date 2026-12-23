// movie: swf=11.8 size=320:240 fps=30
import flash.display.*;
import flash.text.engine.*;
import flash.geom.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var fd = new FontDescription("_sans");
      fd.fontLookup = FontLookup.DEVICE;
      var ef = new ElementFormat(fd, 20, 0x112233);
      var blk = new TextBlock();
      var el = new TextElement("Hello FTE world, a longer line that should wrap into several lines.", ef);
      var grp = new GroupElement();
      grp.setElements(flash.Vector.ofArray([cast el]));
      blk.content = grp;
      var line = blk.createTextLine(null, 120);
      T.check(line != null, 1);
      var n = 0;
      var c = new Sprite();
      var y = 0.;
      var last:TextLine = null;
      while (line != null) {
        line.y = y + line.ascent;
        y += line.height;
        c.addChild(line);
        n++;
        last = line;
        line = blk.createTextLine(last, 120);
      }
      T.check(n >= 2, 2);
      T.check(c.width > 30, 3);
      flash.Lib.current.addChild(c);
      var bd = new BitmapData(140, Std.int(y) + 4, false, 0xffffff);
      bd.draw(c);
      T.check(bd.getColorBoundsRect(0xffffff, 0xffffff, false).width > 20, 4);
      T.check(blk.firstLine != null && blk.lastLine != null, 5);
      var a = blk.firstLine.getAtomBounds(0);
      T.check(a.width > 1, 6);
      T.check(blk.firstLine.atomCount > 3, 7);
      var tb2 = new TextBlock(new TextElement("x", ef));
      tb2.textJustifier = new SpaceJustifier("en", LineJustification.ALL_BUT_LAST, false);
      tb2.createTextLine(null, 50);
      T.pass();
    });
  }
}
